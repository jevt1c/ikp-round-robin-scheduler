/*
 * Niti Scheduler-a koje rade sa Worker-ima:
 *   TD - dodela zadataka Worker-ima (Round Robin),
 *   TW - prijem veza, prijava i rezultata od Worker-a.
 */
#include "Scheduler.h"
#include "Net.h"
#include "Log.h"

#include <stdlib.h>

static const long SELECT_TIMEOUT_US = 100 * 1000;

void Scheduler::RunDispatchThread()
{
    Task task;

    /* Pop vraca false kada je red zaustavljen (gasenje). */
    while (taskQueue_.Pop(&task))
    {
        bool reportedWaiting = false;

        for (;;)
        {
            uint32_t workerId = 0;
            LONG active = 0;
            DispatchResult r = workers_.Dispatch(task, AssignTask, this, &workerId, &active);

            if (r == DISPATCH_OK)
            {
                LogPrint("Zadatak %u -> Worker %u (aktivnih: %ld)", task.taskId, workerId, active);
                break;
            }

            if (r == DISPATCH_SEND_FAILED)
            {
                /* Taj Worker se vise ne bira; odmah probamo sledeceg. */
                LogPrint("Slanje zadatka %u Worker-u %u nije uspelo, bira se drugi.", task.taskId, workerId);
                continue;
            }

            /* DISPATCH_NO_WORKER: zadatak ceka dok se neki Worker ne prijavi. */
            if (!reportedWaiting)
            {
                LogPrint("Nema slobodnog Worker-a, zadatak %u ceka.", task.taskId);
                reportedWaiting = true;
            }

            HANDLE available = workers_.AvailableEvent();
            if (WaitForSingleObject(available, 0) == WAIT_OBJECT_0)
            {
                /* Event je postavljen, a ipak niko nije izabran: preostali Worker-i
                   su oni kojima slanje nije uspelo. TW ce ih uskoro ukloniti. */
                if (WaitForSingleObject(stopEvent_, 50) == WAIT_OBJECT_0)
                    return;
            }
            else
            {
                HANDLE handles[2] = { stopEvent_, available };
                if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0)
                    return; /* gasenje */
            }
        }
    }
}

void Scheduler::AssignTask(uint32_t taskId, uint32_t workerId, void* context)
{
    Scheduler* self = (Scheduler*)context;
    EnterCriticalSection(&self->tasksLock_);
    TaskEntry* e = (TaskEntry*)self->tasks_.Get(taskId);
    if (e != NULL)
        e->workerId = workerId;
    LeaveCriticalSection(&self->tasksLock_);
}

/* Kontekst za RequeueTask. */
struct RequeueContext
{
    uint32_t       workerId;
    BlockingQueue* queue;
    LONG           count;
};

/* Visitor: zadatak uklonjenog Worker-a vraca u red zadataka. */
static void RequeueTask(uint32_t key, void* value, void* context)
{
    (void)key;
    RequeueContext* rc = (RequeueContext*)context;
    TaskEntry* e = (TaskEntry*)value;
    if (e->workerId != rc->workerId)
        return;

    e->workerId = 0; /* ponovo ceka u redu */
    if (rc->queue->Push(&e->task))
        rc->count++;
    else
        LogPrint("Zadatak %u nije vracen u red: nema memorije.", e->task.taskId);
}

LONG Scheduler::RequeueTasks(uint32_t workerId)
{
    /* id 0 ima Worker koji se nije ni prijavio, ali i svi zadaci koji cekaju u redu. */
    if (workerId == 0)
        return 0;

    RequeueContext rc = { workerId, &taskQueue_, 0 };
    EnterCriticalSection(&tasksLock_);
    tasks_.ForEach(RequeueTask, &rc);
    LeaveCriticalSection(&tasksLock_);
    return rc.count;
}

void Scheduler::RunWorkerThread()
{
    WorkerEntry* ready[MAX_WORKERS];

    while (!IsStopping())
    {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(workerListen_, &set);
        workers_.AddSocketsToSet(&set);

        timeval timeout = { 0, SELECT_TIMEOUT_US };
        int r = select(0, &set, NULL, NULL, &timeout);
        if (r == SOCKET_ERROR)
        {
            LogPrint("TW: select greska %d", WSAGetLastError());
            WaitForSingleObject(stopEvent_, 100);
            continue;
        }
        if (r == 0)
            continue;

        if (FD_ISSET(workerListen_, &set))
            AcceptWorker();

        int n = workers_.CollectReady(&set, ready, MAX_WORKERS);
        for (int i = 0; i < n; i++)
        {
            WorkerEntry* w = ready[i];
            if (!HandleWorkerMessage(w))
            {
                uint32_t id = w->id;
                LONG lost = workers_.Remove(w); /* posle ovoga w ne postoji */
                LONG requeued = RequeueTasks(id);
                if (lost > 0 || requeued > 0)
                    LogPrint("Worker %u uklonjen; imao je %ld nezavrsenih zadataka, vraceno u red: %ld.",
                             id, lost, requeued);
                else
                    LogPrint("Worker %u uklonjen.", id);
            }
        }
    }
}

void Scheduler::AcceptWorker()
{
    SOCKET s = accept(workerListen_, NULL, NULL);
    if (s == INVALID_SOCKET)
    {
        LogPrint("TW: accept greska %d", WSAGetLastError());
        return;
    }
    NetSetNoDelay(s);

    if (workers_.Add(s) == NULL)
    {
        LogPrint("TW: previse Worker-a (%d), veza se odbija.", MAX_WORKERS);
        NetClose(s);
        return;
    }
    LogPrint("Nova veza na portu za Worker-e, ceka se REGISTER.");
}

bool Scheduler::HandleWorkerMessage(WorkerEntry* w)
{
    Message m;
    int r = ProtoReceive(w->socket, &m);
    if (r == 0)
    {
        LogPrint("Worker %u zatvorio vezu.", w->id);
        return false;
    }
    if (r < 0)
    {
        LogPrint("Worker %u: greska pri prijemu (WSA %d), veza se zatvara.", w->id, WSAGetLastError());
        return false;
    }

    switch (m.type)
    {
    case MSG_REGISTER:
    {
        /* Prvo ACK, pa tek onda prijava: tako Worker sigurno prvo dobije ACK,
           a tek posle toga TD moze da mu posalje TASK. */
        EnterCriticalSection(&w->sendLock);
        bool sent = ProtoSendAck(w->socket, MSG_REGISTER, 0);
        LeaveCriticalSection(&w->sendLock);
        if (!sent)
            return false;

        workers_.MarkRegistered(w);
        LogPrint("Worker %u prijavljen.", w->id);
        return true;
    }

    case MSG_ACK:
        LogPrint("Worker %u potvrdio %s %u.", w->id, ProtoTypeName(m.ack.ackedType), m.ack.taskId);
        return true;

    case MSG_RESULT:
    {
        EnterCriticalSection(&w->sendLock);
        bool sent = ProtoSendAck(w->socket, MSG_RESULT, m.result.taskId);
        LeaveCriticalSection(&w->sendLock);

        InterlockedDecrement(&w->activeTasks);
        InterlockedIncrement(&w->completedTasks);

        EnterCriticalSection(&tasksLock_);
        TaskEntry* e = (TaskEntry*)tasks_.Remove(m.result.taskId);
        LeaveCriticalSection(&tasksLock_);

        if (e == NULL)
        {
            LogPrint("Worker %u vratio rezultat za nepoznat zadatak %u.", w->id, m.result.taskId);
        }
        else
        {
            ResultItem item;
            item.clientId = e->clientId;
            item.result = m.result;
            free(e);
            resultQueue_.Push(&item);
            LogPrint("Worker %u vratio rezultat zadatka %u = %lld.",
                     w->id, m.result.taskId, (long long)m.result.value);
        }
        return sent;
    }

    default:
        LogPrint("Worker %u poslao neocekivanu poruku %s, ignorise se.", w->id, ProtoTypeName(m.type));
        return true;
    }
}
