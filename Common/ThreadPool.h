#pragma once

#include <winsock2.h>
#include <windows.h>

#include "BlockingQueue.h"

/*
 * Thread pool: unapred napravljen broj niti koje uzimaju poslove iz reda.
 *
 * Posao je struktura fiksne velicine (jobSize) koja se kopira u red.
 * Svaka nit u petlji: uzme posao iz reda (ceka na semaforu ako je red prazan),
 * pozove handler, pa uzme sledeci. Kada su sve niti zauzete, poslovi cekaju u redu.
 *
 * Gasenje: Shutdown zaustavi red, niti izadju same, a Shutdown ih saceka
 * i zatvori njihove handle-ove. Poslovi koji su ostali u redu se odbacuju.
 */
class ThreadPool
{
public:
    /* Funkcija koja obradjuje jedan posao. job pokazuje na kopiju posla
       (vazi samo tokom poziva), context je ono sto je prosledjeno u Init. */
    typedef void (*JobHandler)(void* job, void* context);

    /* Prazan pool; niti pravi Init. */
    ThreadPool();

    /* Pravi red i threadCount niti (najvise MAXIMUM_WAIT_OBJECTS = 64).
       Vraca false ako nesto ne uspe; tada je sve vec pocisceno. */
    bool Init(int threadCount, size_t jobSize, JobHandler handler, void* context);

    /* Stavlja kopiju posla u red. */
    bool Submit(const void* job);

    /* Zaustavlja red, ceka da sve niti izadju i oslobadja sve resurse. */
    void Shutdown();

    /* Broj poslova koji cekaju u redu. */
    size_t PendingJobs() { return queue_.Count(); }

    /* Broj niti koje trenutno obradjuju posao. */
    LONG BusyThreads() const { return InterlockedCompareExchange((volatile LONG*)&busyThreads_, 0, 0); }

    /* Broj niti u pool-u. */
    int ThreadCount() const { return threadCount_; }

private:
    /* Funkcija svake niti: uzima poslove iz reda i poziva handler (param je pokazivac na pool). */
    static DWORD WINAPI ThreadMain(LPVOID param);

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    BlockingQueue  queue_;
    HANDLE*        threads_;
    int            threadCount_;
    size_t         jobSize_;
    JobHandler     handler_;
    void*          context_;
    volatile LONG  busyThreads_;
};
