/*
 * Niti Scheduler-a koje rade sa klijentima:
 *   TK - prijem veza i zadataka od klijenata,
 *   TR - slanje rezultata klijentima.
 */
#include "Scheduler.h"
#include "Net.h"
#include "Log.h"

#include <stdlib.h>

/* select ceka najvise ovoliko, da bi nit cesto proverila da li je gasenje. */
static const long SELECT_TIMEOUT_US = 100 * 1000;

/* Visitor: dodaje soket klijenta u fd_set. */
static void AddClientToSet(uint32_t key, void* value, void* context)
{
    (void)key;
    FD_SET(((ClientEntry*)value)->socket, (fd_set*)context);
}

/* Kontekst za CollectReadyClient. */
struct ReadyClients
{
    const fd_set* set;
    ClientEntry** list;
    int           count;
    int           max;
};

/* Visitor: pamti klijente ciji je soket spreman za citanje. */
static void CollectReadyClient(uint32_t key, void* value, void* context)
{
    (void)key;
    ReadyClients* r = (ReadyClients*)context;
    ClientEntry* c = (ClientEntry*)value;
    if (r->count < r->max && FD_ISSET(c->socket, (fd_set*)r->set))
        r->list[r->count++] = c;
}

void Scheduler::RunClientThread()
{
    ClientEntry* ready[MAX_CLIENTS];

    while (!IsStopping())
    {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(clientListen_, &set);

        /* Samo TK menja mapu klijenata, ali je TR cita, pa i TK cita pod (deljenim) lock-om. */
        AcquireSRWLockShared(&clientsLock_);
        clients_.ForEach(AddClientToSet, &set);
        ReleaseSRWLockShared(&clientsLock_);

        timeval timeout = { 0, SELECT_TIMEOUT_US };
        int r = select(0, &set, NULL, NULL, &timeout);
        if (r == SOCKET_ERROR)
        {
            LogPrint("TK: select greska %d", WSAGetLastError());
            WaitForSingleObject(stopEvent_, 100); /* da ne vrti petlju bez pauze */
            continue;
        }
        if (r == 0)
            continue; /* isteklo vreme: proveri gasenje i ponovo */

        if (FD_ISSET(clientListen_, &set))
            AcceptClient();

        /* Prvo skupimo spremne klijente, pa ih tek onda obradjujemo,
           jer obrada moze da ukloni klijenta iz mape (a ForEach ne sme da menja mapu). */
        ReadyClients rc = { &set, ready, 0, MAX_CLIENTS };
        AcquireSRWLockShared(&clientsLock_);
        clients_.ForEach(CollectReadyClient, &rc);
        ReleaseSRWLockShared(&clientsLock_);

        for (int i = 0; i < rc.count; i++)
        {
            if (!HandleClientMessage(ready[i]))
                RemoveClient(ready[i]);
        }
    }
}

void Scheduler::AcceptClient()
{
    SOCKET s = accept(clientListen_, NULL, NULL);
    if (s == INVALID_SOCKET)
    {
        LogPrint("TK: accept greska %d", WSAGetLastError());
        return;
    }

    AcquireSRWLockShared(&clientsLock_);
    size_t count = clients_.Count();
    ReleaseSRWLockShared(&clientsLock_);
    if (count >= (size_t)MAX_CLIENTS)
    {
        LogPrint("TK: previse klijenata (%d), veza se odbija.", MAX_CLIENTS);
        NetClose(s);
        return;
    }

    NetSetNoDelay(s);

    ClientEntry* c = (ClientEntry*)calloc(1, sizeof(ClientEntry));
    if (c == NULL)
    {
        NetClose(s);
        return;
    }
    c->id = nextClientId_++;
    c->socket = s;
    InitializeCriticalSection(&c->sendLock);

    AcquireSRWLockExclusive(&clientsLock_);
    bool ok = clients_.Put(c->id, c);
    ReleaseSRWLockExclusive(&clientsLock_);

    if (!ok)
    {
        NetClose(s);
        DeleteCriticalSection(&c->sendLock);
        free(c);
        return;
    }
    LogPrint("Client %u povezan.", c->id);
}

bool Scheduler::HandleClientMessage(ClientEntry* c)
{
    Message m;
    int r = ProtoReceive(c->socket, &m);
    if (r == 0)
    {
        LogPrint("Client %u zatvorio vezu.", c->id);
        return false;
    }
    if (r < 0)
    {
        LogPrint("Client %u: greska pri prijemu (WSA %d), veza se zatvara.", c->id, WSAGetLastError());
        return false;
    }

    switch (m.type)
    {
    case MSG_TASK:
    {
        TaskEntry* e = (TaskEntry*)calloc(1, sizeof(TaskEntry));
        if (e == NULL)
            return false;

        uint32_t id = nextTaskId_++;
        if (nextTaskId_ == 0)
            nextTaskId_ = 1; /* id 0 znaci "nema id-a" */

        e->task = m.task;
        e->task.taskId = id;
        e->clientId = c->id;
        e->workerId = 0;

        /* ACK se salje pre nego sto zadatak udje u red, da klijent sigurno
           prvo dobije ACK, pa tek onda RESULT (RESULT salje druga nit, TR). */
        EnterCriticalSection(&c->sendLock);
        bool sent = ProtoSendAck(c->socket, MSG_TASK, id);
        LeaveCriticalSection(&c->sendLock);
        if (!sent)
        {
            free(e);
            return false;
        }

        EnterCriticalSection(&tasksLock_);
        bool stored = tasks_.Put(id, e);
        LeaveCriticalSection(&tasksLock_);
        if (!stored)
        {
            free(e);
            return false;
        }

        Task copy = e->task; /* red cuva kopiju */
        taskQueue_.Push(&copy);
        InterlockedIncrement(&tasksReceived_);

        LogPrint("Zadatak %u od klijenta %u: op %u, %lld..%lld",
                 id, c->id, (unsigned)copy.operation, (long long)copy.start, (long long)copy.end);
        return true;
    }

    case MSG_ACK:
        LogPrint("Client %u potvrdio %s %u.", c->id, ProtoTypeName(m.ack.ackedType), m.ack.taskId);
        return true;

    default:
        LogPrint("Client %u poslao neocekivanu poruku %s, ignorise se.", c->id, ProtoTypeName(m.type));
        return true;
    }
}

void Scheduler::RemoveClient(ClientEntry* c)
{
    /* Iskljucivi lock ceka da TR zavrsi eventualno slanje ovom klijentu. */
    AcquireSRWLockExclusive(&clientsLock_);
    clients_.Remove(c->id);
    ReleaseSRWLockExclusive(&clientsLock_);

    /* Zadaci ovog klijenta ostaju u mapi zadataka; kada stigne njihov rezultat,
       TR nece naci klijenta i rezultat ce odbaciti. */
    NetClose(c->socket);
    DeleteCriticalSection(&c->sendLock);
    free(c);
}

void Scheduler::RunResultThread()
{
    ResultItem item;

    /* Pop vraca false kada je red zaustavljen (gasenje). */
    while (resultQueue_.Pop(&item))
    {
        AcquireSRWLockShared(&clientsLock_);
        ClientEntry* c = (ClientEntry*)clients_.Get(item.clientId);
        bool sent = false;
        if (c != NULL)
        {
            EnterCriticalSection(&c->sendLock);
            sent = ProtoSendResult(c->socket, item.result);
            LeaveCriticalSection(&c->sendLock);
        }
        ReleaseSRWLockShared(&clientsLock_);

        if (c == NULL)
            LogPrint("Rezultat zadatka %u se odbacuje: klijent %u vise nije povezan.",
                     item.result.taskId, item.clientId);
        else if (!sent)
            LogPrint("Rezultat zadatka %u nije poslat klijentu %u.", item.result.taskId, item.clientId);
        else
        {
            InterlockedIncrement(&resultsSent_);
            LogPrint("Rezultat zadatka %u = %lld poslat klijentu %u.",
                     item.result.taskId, (long long)item.result.value, item.clientId);
        }
    }
}
