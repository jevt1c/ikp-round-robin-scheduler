#include "ThreadPool.h"

#include <stdlib.h>

ThreadPool::ThreadPool()
    : threads_(NULL), threadCount_(0), jobSize_(0), handler_(NULL), context_(NULL), busyThreads_(0)
{
}

bool ThreadPool::Init(int threadCount, size_t jobSize, JobHandler handler, void* context)
{
    if (threadCount <= 0 || threadCount > MAXIMUM_WAIT_OBJECTS || handler == NULL)
        return false;

    if (!queue_.Init(jobSize, 64))
        return false;

    threads_ = (HANDLE*)calloc(threadCount, sizeof(HANDLE));
    if (threads_ == NULL)
    {
        queue_.Destroy();
        return false;
    }

    jobSize_ = jobSize;
    handler_ = handler;
    context_ = context;
    busyThreads_ = 0;

    for (int i = 0; i < threadCount; i++)
    {
        threads_[i] = CreateThread(NULL, 0, ThreadMain, this, 0, NULL);
        if (threads_[i] == NULL)
        {
            threadCount_ = i; /* ugasi samo one koje su napravljene */
            Shutdown();
            return false;
        }
    }
    threadCount_ = threadCount;
    return true;
}

bool ThreadPool::Submit(const void* job)
{
    return queue_.Push(job);
}

void ThreadPool::Shutdown()
{
    if (threads_ == NULL)
        return;

    queue_.Stop();
    if (threadCount_ > 0)
        WaitForMultipleObjects(threadCount_, threads_, TRUE, INFINITE);

    for (int i = 0; i < threadCount_; i++)
        CloseHandle(threads_[i]);

    free(threads_);
    threads_ = NULL;
    threadCount_ = 0;
    queue_.Destroy();
}

DWORD WINAPI ThreadPool::ThreadMain(LPVOID param)
{
    ThreadPool* pool = (ThreadPool*)param;

    /* Svaka nit ima svoj bafer za posao, zauzet jednom. */
    void* job = malloc(pool->jobSize_);
    if (job == NULL)
        return 1;

    while (pool->queue_.Pop(job, INFINITE))
    {
        InterlockedIncrement(&pool->busyThreads_);
        pool->handler_(job, pool->context_);
        InterlockedDecrement(&pool->busyThreads_);
    }

    free(job);
    return 0;
}
