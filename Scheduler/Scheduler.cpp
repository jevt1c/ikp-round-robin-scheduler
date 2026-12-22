#include "Scheduler.h"
#include "Net.h"
#include "Log.h"

#include <stdio.h>
#include <stdlib.h>

/* Pocetna velicina struktura; sve se same prosiruju. */
static const size_t INITIAL_QUEUE_CAPACITY = 64;
static const size_t INITIAL_MAP_BUCKETS = 64;

Scheduler::Scheduler()
    : clientListen_(INVALID_SOCKET), workerListen_(INVALID_SOCKET),
      tasksLockInit_(false), nextTaskId_(1), nextClientId_(1),
      stopEvent_(NULL), threadCount_(0), tasksReceived_(0), resultsSent_(0)
{
    InitializeSRWLock(&clientsLock_);
    for (int i = 0; i < 4; i++)
        threads_[i] = NULL;
}

bool Scheduler::Start(unsigned short clientPort, unsigned short workerPort)
{
    stopEvent_ = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (stopEvent_ == NULL)
    {
        printf("Greska: CreateEvent (%lu)\n", GetLastError());
        Cleanup();
        return false;
    }

    if (!taskQueue_.Init(sizeof(Task), INITIAL_QUEUE_CAPACITY) ||
        !resultQueue_.Init(sizeof(ResultItem), INITIAL_QUEUE_CAPACITY) ||
        !tasks_.Init(INITIAL_MAP_BUCKETS) ||
        !clients_.Init(INITIAL_MAP_BUCKETS) ||
        !workers_.Init())
    {
        printf("Greska: nema memorije za strukture.\n");
        Cleanup();
        return false;
    }
    InitializeCriticalSection(&tasksLock_);
    tasksLockInit_ = true;

    clientListen_ = NetCreateListenSocket(clientPort);
    workerListen_ = NetCreateListenSocket(workerPort);
    if (clientListen_ == INVALID_SOCKET || workerListen_ == INVALID_SOCKET)
    {
        printf("Greska: ne mogu da otvorim port %u ili %u (WSA %d).\n",
               clientPort, workerPort, WSAGetLastError());
        Cleanup();
        return false;
    }

    LPTHREAD_START_ROUTINE mains[4] = {
        ClientThreadMain, DispatchThreadMain, WorkerThreadMain, ResultThreadMain
    };
    for (int i = 0; i < 4; i++)
    {
        threads_[i] = CreateThread(NULL, 0, mains[i], this, 0, NULL);
        if (threads_[i] == NULL)
        {
            printf("Greska: CreateThread (%lu)\n", GetLastError());
            Stop(); /* zaustavlja i ceka niti koje su vec pokrenute */
            return false;
        }
        threadCount_++;
    }

    printf("Scheduler radi. Port za klijente: %u, port za Worker-e: %u.\n",
           NetGetLocalPort(clientListen_), NetGetLocalPort(workerListen_));
    return true;
}

/* Visitor za HashMap::ForEach: javlja klijentu da se Scheduler gasi. */
static void SendShutdownToClient(uint32_t key, void* value, void* context)
{
    (void)key;
    (void)context;
    ProtoSendEmpty(((ClientEntry*)value)->socket, MSG_SHUTDOWN); /* ako ne uspe, veza se svakako zatvara */
}

void Scheduler::Stop()
{
    /* 1. Zastavica za kraj. TK i TW je vide posle najvise jednog select timeout-a. */
    if (stopEvent_ != NULL)
        SetEvent(stopEvent_);

    /* 2. Budi TD i TR koji cekaju u Pop. */
    taskQueue_.Stop();
    resultQueue_.Stop();

    /* 3. Ceka da sve niti izadju. */
    if (threadCount_ > 0)
    {
        WaitForMultipleObjects(threadCount_, threads_, TRUE, INFINITE);
        for (int i = 0; i < threadCount_; i++)
        {
            CloseHandle(threads_[i]);
            threads_[i] = NULL;
        }
        threadCount_ = 0;
    }

    /* 4. Sada nijedna nit ne radi, pa ne treba zakljucavanje. Salje se tek ovde, a ne na
          pocetku: inace bi TW video da Worker-i odlaze i vracao njihove zadatke u red. */
    clients_.ForEach(SendShutdownToClient, NULL);
    workers_.SendShutdown();

    /* 5. Zatvara sokete i oslobadja sve. */
    Cleanup();
}

/* Visitor za HashMap::ForEach: zatvara soket klijenta i oslobadja ga. */
static void FreeClient(uint32_t key, void* value, void* context)
{
    (void)key;
    (void)context;
    ClientEntry* c = (ClientEntry*)value;
    NetClose(c->socket);
    DeleteCriticalSection(&c->sendLock);
    free(c);
}

/* Visitor za HashMap::ForEach: oslobadja zadatak. */
static void FreeTask(uint32_t key, void* value, void* context)
{
    (void)key;
    (void)context;
    free(value);
}

void Scheduler::Cleanup()
{
    NetClose(clientListen_);
    NetClose(workerListen_);
    clientListen_ = INVALID_SOCKET;
    workerListen_ = INVALID_SOCKET;

    /* Mapa ne oslobadja vrednosti, pa ih oslobadjamo mi, pa tek onda mapu. */
    clients_.ForEach(FreeClient, NULL);
    clients_.Destroy();

    tasks_.ForEach(FreeTask, NULL);
    tasks_.Destroy();

    workers_.Destroy();

    /* Elementi redova su kopije (Task, ResultItem), nemaju svoju memoriju. */
    taskQueue_.Destroy();
    resultQueue_.Destroy();

    if (tasksLockInit_)
    {
        DeleteCriticalSection(&tasksLock_);
        tasksLockInit_ = false;
    }
    if (stopEvent_ != NULL)
    {
        CloseHandle(stopEvent_);
        stopEvent_ = NULL;
    }
}

bool Scheduler::IsStopping() const
{
    return WaitForSingleObject(stopEvent_, 0) == WAIT_OBJECT_0;
}

void Scheduler::PrintStatus()
{
    AcquireSRWLockShared(&clientsLock_);
    size_t clientCount = clients_.Count();
    ReleaseSRWLockShared(&clientsLock_);

    EnterCriticalSection(&tasksLock_);
    size_t inProgress = tasks_.Count();
    LeaveCriticalSection(&tasksLock_);

    printf("---- Stanje ----\n");
    printf("Klijenata: %zu\n", clientCount);
    printf("Primljeno zadataka: %ld, poslato rezultata: %ld\n",
           InterlockedCompareExchange(&tasksReceived_, 0, 0), InterlockedCompareExchange(&resultsSent_, 0, 0));
    printf("Zadataka u toku: %zu (u redu za dodelu: %zu, rezultata u redu za slanje: %zu)\n",
           inProgress, taskQueue_.Count(), resultQueue_.Count());
    workers_.PrintStatus();
    printf("----------------\n");
}

DWORD WINAPI Scheduler::ClientThreadMain(LPVOID param)
{
    ((Scheduler*)param)->RunClientThread();
    return 0;
}

DWORD WINAPI Scheduler::DispatchThreadMain(LPVOID param)
{
    ((Scheduler*)param)->RunDispatchThread();
    return 0;
}

DWORD WINAPI Scheduler::WorkerThreadMain(LPVOID param)
{
    ((Scheduler*)param)->RunWorkerThread();
    return 0;
}

DWORD WINAPI Scheduler::ResultThreadMain(LPVOID param)
{
    ((Scheduler*)param)->RunResultThread();
    return 0;
}
