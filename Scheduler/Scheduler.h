#pragma once

#include <winsock2.h>
#include <windows.h>
#include <stdint.h>

#include "BlockingQueue.h"
#include "HashMap.h"
#include "WorkerList.h"
#include "SchedulerTypes.h"

/* Najvise klijenata: jedan soket u fd_set-u niti TK zauzima soket za osluskivanje. */
const int MAX_CLIENTS = FD_SETSIZE - 1;

/*
 * Scheduler: prima zadatke od klijenata i deli ih Worker-ima (Round Robin).
 *
 * Niti:
 *   TK - select nad soketom za klijente i soketima klijenata; prima TASK, vraca ACK,
 *        upisuje zadatak u mapu zadataka i u red zadataka.
 *   TD - skida zadatke iz reda zadataka, bira Worker-a i salje mu TASK.
 *   TW - select nad soketom za Worker-e i soketima Worker-a; prima REGISTER, ACK, RESULT.
 *        Za RESULT vraca ACK, smanjuje brojac Worker-a i upisuje rezultat u red rezultata.
 *   TR - skida rezultate iz reda rezultata i salje ih klijentima.
 *
 * Main nit poziva Start, ceka komandu korisnika i poziva Stop.
 */
class Scheduler
{
public:
    Scheduler();

    /* Otvara sokete, pravi strukture i pokrece niti. Ako ne uspe, sve pocisti i vrati false. */
    bool Start(unsigned short clientPort, unsigned short workerPort);

    /* Uredno gasenje: zaustavlja niti, ceka ih, zatvara sokete i oslobadja svu memoriju. */
    void Stop();

    /* Ispis stanja: Worker-i, broj klijenata, zadaci u toku i u redovima. */
    void PrintStatus();

private:
    /* Ulazne tacke niti (param je pokazivac na Scheduler). */
    static DWORD WINAPI ClientThreadMain(LPVOID param);   /* TK */
    static DWORD WINAPI DispatchThreadMain(LPVOID param); /* TD */
    static DWORD WINAPI WorkerThreadMain(LPVOID param);   /* TW */
    static DWORD WINAPI ResultThreadMain(LPVOID param);   /* TR */

    /* SchedulerClients.cpp */
    void RunClientThread();
    void AcceptClient();
    bool HandleClientMessage(ClientEntry* c);
    void RemoveClient(ClientEntry* c);
    void RunResultThread();

    /* SchedulerWorkers.cpp */
    void RunDispatchThread();
    void RunWorkerThread();
    void AcceptWorker();
    bool HandleWorkerMessage(WorkerEntry* w);

    /* (TD) Upisuje u zapis zadatka kom Worker-u je dodeljen (AssignHandler). */
    static void AssignTask(uint32_t taskId, uint32_t workerId, void* context);

    /* (TW) Vraca u red sve zadatke uklonjenog Worker-a. Vraca koliko ih je bilo. */
    LONG RequeueTasks(uint32_t workerId);

    /* Da li je zatrazeno gasenje. */
    bool IsStopping() const;

    /* Oslobadja sve sto je napravljeno (koristi i Start kad ne uspe). */
    void Cleanup();

    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    SOCKET clientListen_;
    SOCKET workerListen_;

    BlockingQueue taskQueue_;    /* Task: TK -> TD */
    BlockingQueue resultQueue_;  /* ResultItem: TW -> TR */

    HashMap          tasks_;     /* id zadatka -> TaskEntry* */
    CRITICAL_SECTION tasksLock_;
    bool             tasksLockInit_;

    HashMap  clients_;           /* id klijenta -> ClientEntry* */
    SRWLOCK  clientsLock_;       /* TK menja (exclusive), TR cita (shared) */

    WorkerList workers_;

    uint32_t nextTaskId_;        /* menja samo TK */
    uint32_t nextClientId_;      /* menja samo TK */

    HANDLE stopEvent_;           /* manual-reset: postavljen = gasenje */
    HANDLE threads_[4];
    int    threadCount_;

    volatile LONG tasksReceived_;  /* statistika za ispis */
    volatile LONG resultsSent_;
};
