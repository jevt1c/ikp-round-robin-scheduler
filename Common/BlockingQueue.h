#pragma once

#include <winsock2.h>
#include <windows.h>

#include "RingBuffer.h"

/*
 * Thread-safe red za sablon proizvodjac - potrosac.
 *
 * Unutra je prosirivi RingBuffer. Kriticna sekcija stiti head, tail i count,
 * a semafor broji koliko elemenata ima u redu, pa potrosac ceka bez
 * aktivnog cekanja. Posto se red prosiruje, proizvodjac nikad ne ceka na
 * slobodno mesto i zato nema drugog semafora ("ima mesta").
 *
 * Za uredno gasenje postoji dogadjaj (event) stop: kada se postavi,
 * svi potrosaci koji cekaju u Pop odmah izlaze sa false.
 */
class BlockingQueue
{
public:
    /* Prazan red; resurse zauzima Init. */
    BlockingQueue();

    /* Pravi red za elemente velicine elemSize. Vraca false ako ne uspe. */
    bool Init(size_t elemSize, size_t initialCapacity);

    /* Oslobadja memoriju, kriticnu sekciju i handle-ove.
       Poziva se tek kada nijedna nit vise ne koristi red. */
    void Destroy();

    /* Dodaje kopiju elementa na kraj reda i budi jednog potrosaca. */
    bool Push(const void* elem);

    /* Ceka da u redu bude element (najduze timeoutMs) i kopira ga u out.
       Vraca false ako je red zaustavljen (Stop), ako je isteklo vreme ili greska. */
    bool Pop(void* out, DWORD timeoutMs = INFINITE);

    /* Zaustavlja red: sve niti koje cekaju (i koje ce tek cekati) u Pop izlaze sa false. */
    void Stop();

    /* Da li je pozvan Stop. */
    bool IsStopped() const;

    /* Broj elemenata u redu. */
    size_t Count();

private:
    BlockingQueue(const BlockingQueue&) = delete;
    BlockingQueue& operator=(const BlockingQueue&) = delete;

    RingBuffer       buffer_;
    CRITICAL_SECTION cs_;        /* stiti buffer_ */
    HANDLE           semItems_;  /* broj elemenata u redu */
    HANDLE           stopEvent_; /* manual-reset event za gasenje */
    bool             initialized_;
};
