#include "BlockingQueue.h"

#include <limits.h>

BlockingQueue::BlockingQueue()
    : semItems_(NULL), stopEvent_(NULL), initialized_(false)
{
}

bool BlockingQueue::Init(size_t elemSize, size_t initialCapacity)
{
    if (!buffer_.Init(elemSize, initialCapacity))
        return false;

    semItems_ = CreateSemaphore(NULL, 0, LONG_MAX, NULL);
    stopEvent_ = CreateEvent(NULL, TRUE, FALSE, NULL); /* manual-reset, nije postavljen */
    if (semItems_ == NULL || stopEvent_ == NULL)
    {
        if (semItems_ != NULL) CloseHandle(semItems_);
        if (stopEvent_ != NULL) CloseHandle(stopEvent_);
        semItems_ = NULL;
        stopEvent_ = NULL;
        buffer_.Destroy();
        return false;
    }

    InitializeCriticalSection(&cs_);
    initialized_ = true;
    return true;
}

void BlockingQueue::Destroy()
{
    if (!initialized_)
        return;

    CloseHandle(semItems_);
    CloseHandle(stopEvent_);
    semItems_ = NULL;
    stopEvent_ = NULL;
    DeleteCriticalSection(&cs_);
    buffer_.Destroy();
    initialized_ = false;
}

bool BlockingQueue::Push(const void* elem)
{
    EnterCriticalSection(&cs_);
    bool ok = buffer_.Push(elem);
    LeaveCriticalSection(&cs_);

    /* Semafor se javlja van kriticne sekcije: semafori broje, kriticna sekcija stiti. */
    if (ok)
        ReleaseSemaphore(semItems_, 1, NULL);
    return ok;
}

bool BlockingQueue::Pop(void* out, DWORD timeoutMs)
{
    /* stopEvent_ je na indeksu 0, pa ima prednost kada su oba signalizirana. */
    HANDLE handles[2] = { stopEvent_, semItems_ };
    DWORD r = WaitForMultipleObjects(2, handles, FALSE, timeoutMs);
    if (r != WAIT_OBJECT_0 + 1)
        return false; /* stop, timeout ili greska */

    EnterCriticalSection(&cs_);
    bool ok = buffer_.Pop(out);
    LeaveCriticalSection(&cs_);
    return ok;
}

void BlockingQueue::Stop()
{
    SetEvent(stopEvent_);
}

bool BlockingQueue::IsStopped() const
{
    return WaitForSingleObject(stopEvent_, 0) == WAIT_OBJECT_0;
}

size_t BlockingQueue::Count()
{
    EnterCriticalSection(&cs_);
    size_t n = buffer_.Count();
    LeaveCriticalSection(&cs_);
    return n;
}
