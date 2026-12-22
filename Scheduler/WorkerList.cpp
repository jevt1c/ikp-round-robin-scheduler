#include "WorkerList.h"
#include "Net.h"
#include "Log.h"

#include <stdlib.h>
#include <stdio.h>

/* Atomicno citanje brojaca koji druga nit menja Interlocked funkcijama.
   InterlockedCompareExchange(p, 0, 0) upisuje 0 samo ako je vrednost vec 0 (tj. nista ne menja),
   a uvek vraca trenutnu vrednost, uz punu memorijsku barijeru. */
static LONG AtomicRead(volatile LONG* p)
{
    return InterlockedCompareExchange(p, 0, 0);
}

WorkerList::WorkerList()
    : count_(0), lastIndex_(-1), nextId_(1), availableEvent_(NULL)
{
    InitializeSRWLock(&lock_);
    for (int i = 0; i < MAX_WORKERS; i++)
        workers_[i] = NULL;
}

bool WorkerList::Init()
{
    /* manual-reset: ostaje postavljen dok god ima Worker-a, a ne samo za jedno cekanje */
    availableEvent_ = CreateEvent(NULL, TRUE, FALSE, NULL);
    return availableEvent_ != NULL;
}

void WorkerList::Destroy()
{
    AcquireSRWLockExclusive(&lock_);
    for (int i = 0; i < count_; i++)
    {
        NetClose(workers_[i]->socket);
        DeleteCriticalSection(&workers_[i]->sendLock);
        free(workers_[i]);
        workers_[i] = NULL;
    }
    count_ = 0;
    lastIndex_ = -1;
    ReleaseSRWLockExclusive(&lock_);

    if (availableEvent_ != NULL)
    {
        CloseHandle(availableEvent_);
        availableEvent_ = NULL;
    }
}

WorkerEntry* WorkerList::Add(SOCKET s)
{
    WorkerEntry* w = (WorkerEntry*)calloc(1, sizeof(WorkerEntry)); /* sve nule: id 0, brojaci 0, usable 0 */
    if (w == NULL)
        return NULL;
    w->socket = s;
    InitializeCriticalSection(&w->sendLock);

    AcquireSRWLockExclusive(&lock_);
    bool added = count_ < MAX_WORKERS;
    if (added)
        workers_[count_++] = w;
    ReleaseSRWLockExclusive(&lock_);

    if (!added)
    {
        DeleteCriticalSection(&w->sendLock);
        free(w);
        return NULL;
    }
    return w;
}

void WorkerList::MarkRegistered(WorkerEntry* w)
{
    AcquireSRWLockExclusive(&lock_);
    if (w->id == 0)
        w->id = nextId_++;
    InterlockedExchange(&w->usable, 1);
    UpdateAvailableEvent();
    ReleaseSRWLockExclusive(&lock_);
}

LONG WorkerList::Remove(WorkerEntry* w)
{
    AcquireSRWLockExclusive(&lock_);

    int index = -1;
    for (int i = 0; i < count_; i++)
    {
        if (workers_[i] == w)
        {
            index = i;
            break;
        }
    }

    if (index >= 0)
    {
        /* Pomeramo ostale ulevo, da redosled za Round Robin ostane isti. */
        for (int i = index; i < count_ - 1; i++)
            workers_[i] = workers_[i + 1];
        count_--;
        workers_[count_] = NULL;

        /* Ako je uklonjen neko pre poslednjeg izabranog (ili bas on),
           poslednji izabrani se pomerio za jedno mesto ulevo. */
        if (index <= lastIndex_)
            lastIndex_--;

        UpdateAvailableEvent();
    }

    ReleaseSRWLockExclusive(&lock_);

    /* Niko vise ne moze da dodje do w (TD ga trazi samo pod lock-om), pa ga oslobadjamo bez lock-a. */
    LONG lost = AtomicRead(&w->activeTasks);
    NetClose(w->socket);
    DeleteCriticalSection(&w->sendLock);
    free(w);
    return lost;
}

DispatchResult WorkerList::Dispatch(const Task& task, AssignHandler onAssign, void* context,
                                    uint32_t* workerId, LONG* activeAfter)
{
    AcquireSRWLockShared(&lock_);

    /* lastIndex_ menja samo TD (ovde) i TW (Remove, pod iskljucivim lock-om),
       pa TD sme da ga cita bez Interlocked. Upisuje ga atomicno, jer ga PrintStatus
       cita iz druge niti, takodje pod deljenim lock-om. */
    int best = -1;
    for (int k = 0; k < count_; k++)
    {
        int i = (int)(lastIndex_ + 1 + k) % count_; /* krecemo od sledeceg posle poslednjeg, ukrug */
        WorkerEntry* w = workers_[i];
        if (AtomicRead(&w->usable) == 0)
            continue;
        /* Strogo manje: kod jednakih pobedjuje prvi na koga naidjemo (sledeci po redu). */
        if (best < 0 || AtomicRead(&w->activeTasks) < AtomicRead(&workers_[best]->activeTasks))
            best = i;
    }

    if (best < 0)
    {
        ReleaseSRWLockShared(&lock_);
        return DISPATCH_NO_WORKER;
    }

    WorkerEntry* w = workers_[best];
    InterlockedExchange(&lastIndex_, best);
    LONG active = InterlockedIncrement(&w->activeTasks);
    onAssign(task.taskId, w->id, context);

    EnterCriticalSection(&w->sendLock);
    bool sent = ProtoSendTask(w->socket, task);
    LeaveCriticalSection(&w->sendLock);

    if (!sent)
    {
        /* Worker verovatno vise nije tu. Ne biramo ga dok ga TW ne ukloni. */
        InterlockedDecrement(&w->activeTasks);
        InterlockedExchange(&w->usable, 0);
        /* TD ce ovaj zadatak sam poslati drugom, pa TW ne sme da ga vrati u red. */
        onAssign(task.taskId, 0, context);
    }

    *workerId = w->id;
    *activeAfter = active;
    ReleaseSRWLockShared(&lock_);

    return sent ? DISPATCH_OK : DISPATCH_SEND_FAILED;
}

void WorkerList::SendShutdown()
{
    for (int i = 0; i < count_; i++)
        ProtoSendEmpty(workers_[i]->socket, MSG_SHUTDOWN); /* ako ne uspe, veza se svakako zatvara */
}

void WorkerList::AddSocketsToSet(fd_set* set)
{
    AcquireSRWLockShared(&lock_);
    for (int i = 0; i < count_; i++)
        FD_SET(workers_[i]->socket, set);
    ReleaseSRWLockShared(&lock_);
}

int WorkerList::CollectReady(const fd_set* set, WorkerEntry** out, int maxOut)
{
    int n = 0;
    AcquireSRWLockShared(&lock_);
    for (int i = 0; i < count_ && n < maxOut; i++)
    {
        if (FD_ISSET(workers_[i]->socket, (fd_set*)set))
            out[n++] = workers_[i];
    }
    ReleaseSRWLockShared(&lock_);
    return n;
}

int WorkerList::Count()
{
    AcquireSRWLockShared(&lock_);
    int n = count_;
    ReleaseSRWLockShared(&lock_);
    return n;
}

void WorkerList::PrintStatus()
{
    AcquireSRWLockShared(&lock_);

    /* TD moze da menja lastIndex_ dok traje ispis (i on drzi deljeni lock). Zato se cita
       samo jednom: inace bi u istom ispisu dva Worker-a mogla da budu oznacena, ili nijedan. */
    LONG last = AtomicRead(&lastIndex_);

    printf("Worker-a: %d\n", count_);
    for (int i = 0; i < count_; i++)
    {
        WorkerEntry* w = workers_[i];
        printf("  Worker %u: aktivnih %ld, zavrsenih %ld%s%s\n",
               w->id, AtomicRead(&w->activeTasks), AtomicRead(&w->completedTasks),
               w->id == 0 ? " (nije prijavljen)" : "",
               i == last ? "  <- poslednji izabran" : "");
    }
    ReleaseSRWLockShared(&lock_);
}

void WorkerList::UpdateAvailableEvent()
{
    bool any = false;
    for (int i = 0; i < count_; i++)
    {
        if (AtomicRead(&workers_[i]->usable) != 0)
        {
            any = true;
            break;
        }
    }
    if (any)
        SetEvent(availableEvent_);
    else
        ResetEvent(availableEvent_);
}
