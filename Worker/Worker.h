#pragma once

#include <winsock2.h>
#include <windows.h>

#include "ThreadPool.h"
#include "Protocol.h"

/* Podrazumevani broj niti u thread pool-u. */
const int DEFAULT_POOL_THREADS = 4;

/*
 * Worker: prijavi se Scheduler-u i izvrsava zadatke koje dobije.
 *
 * Niti:
 *   main  - Start (povezivanje, REGISTER), komande korisnika, Stop;
 *   TRecv - prima TASK, vraca ACK i stavlja zadatak u red thread pool-a;
 *   T1..Tn (thread pool) - uzimaju zadatke iz reda, racunaju i salju RESULT.
 *
 * Na soket salju TRecv (ACK) i niti pool-a (RESULT), pa slanje stiti sendLock_.
 * Red izmedju TRecv i pool-a je red unutar ThreadPool-a (BlockingQueue sa RingBuffer-om).
 */
class Worker
{
public:
    /* Samo postavlja pocetne vrednosti; resurse zauzima Start. */
    Worker();

    /* Povezuje se, salje REGISTER, ceka ACK, pravi thread pool i pokrece TRecv.
       Ako ne uspe, sve pocisti i vrati false. */
    bool Start(const char* ip, unsigned short port, int poolThreads);

    /* Ceka dok korisnik ne zatrazi kraj (q) ili dok Scheduler ne prekine vezu.
       Usput obradjuje komande s (stanje) i l (ispis). */
    void Run();

    /* Uredno gasenje: TRecv, pa thread pool, pa soket i ostali resursi. */
    void Stop();

    /* Ispis stanja: primljeni i zavrseni zadaci, niti koje rade i poslovi u redu. */
    void PrintStatus();

private:
    /* Ulazna tacka niti TRecv (param je pokazivac na Worker). */
    static DWORD WINAPI ReceiveThreadMain(LPVOID param);

    /* (TRecv) Petlja: prima poruke od Scheduler-a i zadatke stavlja u red pool-a. */
    void RunReceiveThread();

    /* Obrada jednog zadatka u niti pool-a (JobHandler). */
    static void ExecuteJob(void* job, void* context);

    /* Salje ACK pod sendLock_. */
    bool SendAck(uint8_t ackedType, uint32_t taskId);

    /* Salje RESULT pod sendLock_. */
    bool SendResult(const Result& result);

    /* Postavlja stopEvent_ i zastavicu za prekid racunanja. */
    void RequestStop();

    /* Da li je zatrazeno gasenje. */
    bool IsStopping() const;

    /* Oslobadja soket, kriticnu sekciju i event (koristi i Start kad ne uspe). */
    void Cleanup();

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    SOCKET           socket_;
    CRITICAL_SECTION sendLock_;
    bool             sendLockInit_;
    ThreadPool       pool_;
    bool             poolStarted_;
    HANDLE           receiveThread_;
    HANDLE           stopEvent_;    /* manual-reset: postavljen = gasenje */
    volatile long    cancel_;       /* 1 = prekini racunanje (cita ga TaskExecutor) */

    volatile LONG    tasksReceived_;
    volatile LONG    tasksCompleted_;
};
