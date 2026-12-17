#include "Worker.h"
#include "TaskExecutor.h"
#include "Net.h"
#include "Log.h"

#include <stdio.h>
#include <conio.h>

/* select u TRecv ceka najvise ovoliko, da bi nit cesto proverila da li je gasenje. */
static const long SELECT_TIMEOUT_US = 100 * 1000;

Worker::Worker()
    : socket_(INVALID_SOCKET), sendLockInit_(false), poolStarted_(false),
      receiveThread_(NULL), stopEvent_(NULL), cancel_(0),
      tasksReceived_(0), tasksCompleted_(0)
{
}

bool Worker::Start(const char* ip, unsigned short port, int poolThreads)
{
    stopEvent_ = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (stopEvent_ == NULL)
    {
        printf("Greska: CreateEvent (%lu)\n", GetLastError());
        return false;
    }
    InitializeCriticalSection(&sendLock_);
    sendLockInit_ = true;

    /* Pool se pravi pre prijave: cim Scheduler potvrdi REGISTER, moze da posalje TASK. */
    if (!pool_.Init(poolThreads, sizeof(Task), ExecuteJob, this))
    {
        printf("Greska: thread pool sa %d niti nije napravljen.\n", poolThreads);
        Cleanup();
        return false;
    }
    poolStarted_ = true;

    socket_ = NetConnect(ip, port);
    if (socket_ == INVALID_SOCKET)
    {
        printf("Greska: ne mogu da se povezem na Scheduler %s:%u (WSA %d).\n", ip, port, WSAGetLastError());
        Stop();
        return false;
    }
    NetSetNoDelay(socket_);

    /* Prijava: REGISTER, pa ceka ACK(REGISTER). Jos nijedna druga nit ne koristi soket,
       pa ovde ne treba sendLock_. */
    Message m;
    if (!ProtoSendEmpty(socket_, MSG_REGISTER) ||
        ProtoReceive(socket_, &m) != 1 ||
        m.type != MSG_ACK || m.ack.ackedType != MSG_REGISTER)
    {
        printf("Greska: Scheduler nije potvrdio prijavu.\n");
        Stop();
        return false;
    }

    receiveThread_ = CreateThread(NULL, 0, ReceiveThreadMain, this, 0, NULL);
    if (receiveThread_ == NULL)
    {
        printf("Greska: CreateThread (%lu)\n", GetLastError());
        Stop();
        return false;
    }

    printf("Worker prijavljen na Scheduler %s:%u, niti u pool-u: %d.\n", ip, port, poolThreads);
    return true;
}

void Worker::Run()
{
    printf("Komande: s = stanje, l = ispis ukljucen/iskljucen, q = kraj\n");

    /* Main nit ceka gasenje (koje moze da pokrene i TRecv kad Scheduler prekine vezu),
       a izmedju toga proverava da li je pritisnut taster. */
    while (WaitForSingleObject(stopEvent_, 100) == WAIT_TIMEOUT)
    {
        if (!_kbhit())
            continue;

        int c = _getch();
        if (c == 'q')
            break;
        if (c == 's')
            PrintStatus();
        else if (c == 'l')
        {
            LogSetEnabled(!LogIsEnabled());
            printf("Ispis poruka: %s\n", LogIsEnabled() ? "ukljucen" : "iskljucen");
        }
    }
}

void Worker::Stop()
{
    /* 1. Zastavica za kraj: TRecv je vidi posle najvise jednog select timeout-a,
          a niti pool-a prekidaju racunanje (TaskExecutor proverava cancel_). */
    RequestStop();

    /* 2. Prvo TRecv: posle njega niko vise ne poziva pool_.Submit. */
    if (receiveThread_ != NULL)
    {
        WaitForSingleObject(receiveThread_, INFINITE);
        CloseHandle(receiveThread_);
        receiveThread_ = NULL;
    }

    /* 3. Thread pool: zaustavlja red i ceka niti. Zadaci koji nisu poceli se odbacuju. */
    if (poolStarted_)
    {
        pool_.Shutdown();
        poolStarted_ = false;
    }

    /* 4. Sada nijedna nit ne radi: zatvaramo soket i ostalo. */
    Cleanup();
}

void Worker::Cleanup()
{
    NetClose(socket_);
    socket_ = INVALID_SOCKET;

    if (sendLockInit_)
    {
        DeleteCriticalSection(&sendLock_);
        sendLockInit_ = false;
    }
    if (stopEvent_ != NULL)
    {
        CloseHandle(stopEvent_);
        stopEvent_ = NULL;
    }
}

void Worker::RequestStop()
{
    InterlockedExchange((volatile LONG*)&cancel_, 1);
    if (stopEvent_ != NULL)
        SetEvent(stopEvent_);
}

bool Worker::IsStopping() const
{
    return WaitForSingleObject(stopEvent_, 0) == WAIT_OBJECT_0;
}

void Worker::PrintStatus()
{
    /* Brojace menjaju druge niti (Interlocked), pa ih i citamo atomicno. */
    LONG received = InterlockedCompareExchange(&tasksReceived_, 0, 0);
    LONG completed = InterlockedCompareExchange(&tasksCompleted_, 0, 0);

    printf("---- Stanje ----\n");
    printf("Primljeno zadataka: %ld, zavrseno: %ld\n", received, completed);
    printf("Aktivnih: %ld (u radu: %ld, u redu: %zu), niti u pool-u: %d\n",
           received - completed, pool_.BusyThreads(), pool_.PendingJobs(), pool_.ThreadCount());
    printf("----------------\n");
}

bool Worker::SendAck(uint8_t ackedType, uint32_t taskId)
{
    EnterCriticalSection(&sendLock_);
    bool ok = ProtoSendAck(socket_, ackedType, taskId);
    LeaveCriticalSection(&sendLock_);
    return ok;
}

bool Worker::SendResult(const Result& result)
{
    EnterCriticalSection(&sendLock_);
    bool ok = ProtoSendResult(socket_, result);
    LeaveCriticalSection(&sendLock_);
    return ok;
}

DWORD WINAPI Worker::ReceiveThreadMain(LPVOID param)
{
    ((Worker*)param)->RunReceiveThread();
    return 0;
}

void Worker::RunReceiveThread()
{
    while (!IsStopping())
    {
        /* select sa timeout-om, umesto da recv blokira zauvek: tako nit primeti gasenje. */
        fd_set set;
        FD_ZERO(&set);
        FD_SET(socket_, &set);
        timeval timeout = { 0, SELECT_TIMEOUT_US };
        int r = select(0, &set, NULL, NULL, &timeout);
        if (r == SOCKET_ERROR)
        {
            LogPrint("TRecv: select greska %d", WSAGetLastError());
            break;
        }
        if (r == 0)
            continue;

        Message m;
        r = ProtoReceive(socket_, &m);
        if (r == 0)
        {
            printf("Scheduler je zatvorio vezu.\n");
            break;
        }
        if (r < 0)
        {
            printf("Greska pri prijemu (WSA %d), veza se zatvara.\n", WSAGetLastError());
            break;
        }

        switch (m.type)
        {
        case MSG_TASK:
            if (!SendAck(MSG_TASK, m.task.taskId))
            {
                printf("ACK za zadatak %u nije poslat.\n", m.task.taskId);
                RequestStop();
                return;
            }
            InterlockedIncrement(&tasksReceived_);
            LogPrint("Zadatak %u: op %u, %lld..%lld", m.task.taskId, (unsigned)m.task.operation,
                     (long long)m.task.start, (long long)m.task.end);
            pool_.Submit(&m.task); /* red pool-a cuva kopiju */
            break;

        case MSG_ACK:
            LogPrint("Scheduler potvrdio %s %u.", ProtoTypeName(m.ack.ackedType), m.ack.taskId);
            break;

        case MSG_SHUTDOWN:
            printf("Scheduler javlja da se gasi.\n");
            RequestStop();
            return;

        default:
            LogPrint("Neocekivana poruka %s, ignorise se.", ProtoTypeName(m.type));
            break;
        }
    }

    /* Veza je pukla ili je zatrazeno gasenje: budi main nit. */
    RequestStop();
}

void Worker::ExecuteJob(void* job, void* context)
{
    Worker* self = (Worker*)context;
    const Task* task = (const Task*)job;

    Result result;
    result.taskId = task->taskId;
    result.value = 0;

    ExecuteStatus status = ExecuteTask(*task, &self->cancel_, &result.value);
    if (status == EXEC_CANCELLED)
        return; /* gasenje: rezultat se ne salje */
    if (status == EXEC_UNKNOWN_OP)
        LogPrint("Zadatak %u: nepoznata operacija %u, salje se 0.", task->taskId, (unsigned)task->operation);

    if (self->SendResult(result))
    {
        InterlockedIncrement(&self->tasksCompleted_);
        LogPrint("Zadatak %u gotov = %lld (nit %lu).", result.taskId, (long long)result.value, GetCurrentThreadId());
    }
    else
    {
        LogPrint("Rezultat zadatka %u nije poslat (WSA %d).", result.taskId, WSAGetLastError());
    }
}
