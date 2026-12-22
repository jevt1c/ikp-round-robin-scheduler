#pragma once

#include <winsock2.h>
#include <windows.h>
#include <stdint.h>

#include "Protocol.h"

/* Najvise Worker-a: jedan soket u fd_set-u niti TW zauzima soket za osluskivanje. */
const int MAX_WORKERS = FD_SETSIZE - 1;

/* Jedan povezani Worker. */
struct WorkerEntry
{
    uint32_t         id;             /* dodeljuje se pri REGISTER (0 dok se ne prijavi) */
    SOCKET           socket;
    CRITICAL_SECTION sendLock;       /* na soket salju TD (TASK) i TW (ACK) */
    volatile LONG    activeTasks;    /* poslati zadaci za koje RESULT jos nije stigao */
    volatile LONG    completedTasks; /* ukupno vracenih rezultata (za ispis stanja) */
    volatile LONG    usable;         /* 1 kad se prijavi; 0 ako slanje ne uspe */
};

/* Ishod pokusaja da se zadatak dodeli Worker-u. */
enum DispatchResult
{
    DISPATCH_OK,          /* zadatak je poslat */
    DISPATCH_NO_WORKER,   /* nema nijednog prijavljenog Worker-a */
    DISPATCH_SEND_FAILED  /* izabran je Worker, ali slanje nije uspelo */
};

/* Javlja kome je zadatak dodeljen (workerId), ili 0 ako slanje ipak nije uspelo.
   Poziva se iz Dispatch-a, dok je niz Worker-a zakljucan (deljeno). */
typedef void (*AssignHandler)(uint32_t taskId, uint32_t workerId, void* context);

/*
 * Niz Worker-a sa Round Robin izborom.
 *
 * Niz je izabran jer Worker-a ima malo, a pri svakom izboru se prolazi ceo.
 * Stiti ga SRW lock:
 *   - TW menja niz (Add, MarkRegistered, Remove) pod iskljucivim (exclusive) zakljucavanjem;
 *   - TD bira Worker-a i salje mu zadatak (Dispatch) pod deljenim (shared) zakljucavanjem.
 * Brojac activeTasks se menja Interlocked funkcijama: TD ga povecava, TW smanjuje.
 *
 * Redosled zakljucavanja: prvo SRW lock niza, pa sendLock soketa (ili brava koju
 * uzima AssignHandler). Nikad obrnuto.
 */
class WorkerList
{
public:
    /* Prazan niz; resurse zauzima Init. */
    WorkerList();

    /* Pravi lock i event za dostupne Worker-e. Vraca false ako ne uspe. */
    bool Init();

    /* Zatvara sve sokete i oslobadja sve Worker-e. Poziva se kad niti vise ne rade. */
    void Destroy();

    /* (TW) Dodaje Worker-a za novi accepted soket. Worker jos nije prijavljen,
       pa ga Dispatch ne bira. Vraca NULL ako je niz pun ili nema memorije. */
    WorkerEntry* Add(SOCKET s);

    /* (TW) Worker je poslao REGISTER: dodeljuje mu id i ukljucuje ga u izbor. */
    void MarkRegistered(WorkerEntry* w);

    /* (TW) Uklanja Worker-a iz niza, zatvara mu soket i oslobadja ga.
       Vraca koliko je zadataka imao u radu (ti rezultati nece stici). */
    LONG Remove(WorkerEntry* w);

    /* (TD) Bira Worker-a Round Robin mehanizmom (najmanje aktivnih zadataka,
       pocevsi od sledeceg posle poslednjeg izabranog), povecava mu brojac i salje TASK.
       U *workerId upisuje id izabranog, a u *activeAfter njegov broj aktivnih zadataka.
       onAssign se poziva PRE slanja i pod istim zakljucavanjem: kada Remove zavrsi, za svaki
       zadatak poslat tom Worker-u vec je zapisano da je njegov. */
    DispatchResult Dispatch(const Task& task, AssignHandler onAssign, void* context,
                            uint32_t* workerId, LONG* activeAfter);

    /* Salje SHUTDOWN svim Worker-ima. Poziva se pri gasenju, kad niti vise ne rade. */
    void SendShutdown();

    /* (TW) Popunjava fd_set soketima svih Worker-a. */
    void AddSocketsToSet(fd_set* set);

    /* (TW) U niz out upisuje Worker-e ciji su soketi u set-u. Vraca koliko ih je. */
    int CollectReady(const fd_set* set, WorkerEntry** out, int maxOut);

    /* Event koji je postavljen dok postoji bar jedan prijavljen Worker.
       TD ga ceka kada nema kome da dodeli zadatak. */
    HANDLE AvailableEvent() const { return availableEvent_; }

    /* Broj Worker-a u nizu (prijavljenih i neprijavljenih). */
    int Count();

    /* Ispis stanja svih Worker-a. */
    void PrintStatus();

private:
    /* Postavlja ili spusta availableEvent_. Poziva se pod iskljucivim zakljucavanjem. */
    void UpdateAvailableEvent();

    WorkerList(const WorkerList&) = delete;
    WorkerList& operator=(const WorkerList&) = delete;

    WorkerEntry*  workers_[MAX_WORKERS];
    int           count_;
    volatile LONG lastIndex_;   /* indeks poslednjeg izabranog; -1 na pocetku */
    uint32_t      nextId_;      /* sledeci id za Worker-a */
    SRWLOCK       lock_;
    HANDLE        availableEvent_;
};
