#pragma once

#include <stddef.h>

/*
 * Prosirivi kruzni bafer (FIFO red) elemenata fiksne velicine.
 *
 * Elementi se cuvaju po vrednosti (kopiraju se memcpy-jem), u jednom
 * kontinualnom nizu na heap-u. Indeksi head i tail idu ukrug: (i + 1) % kapacitet.
 * Kada se bafer napuni, kapacitet se udvostruci (Grow), pa Push nikad ne odbija
 * element osim ako nema memorije.
 *
 * Nije thread-safe: za rad iz vise niti koristi se BlockingQueue.
 */
class RingBuffer
{
public:
    /* Prazan bafer; memoriju zauzima Init. */
    RingBuffer();

    /* Zauzima memoriju za initialCapacity elemenata velicine elemSize bajtova.
       Vraca false ako je neki argument 0 ili nema memorije. */
    bool Init(size_t elemSize, size_t initialCapacity);

    /* Oslobadja memoriju. Posle poziva objekat moze ponovo da se inicijalizuje. */
    void Destroy();

    /* Kopira element na kraj reda (tail). Ako je bafer pun, prvo ga prosiri.
       Vraca false samo ako prosirenje ne uspe (nema memorije). */
    bool Push(const void* elem);

    /* Kopira element sa pocetka reda (head) u out i uklanja ga.
       Vraca false ako je red prazan. */
    bool Pop(void* out);

    /* Broj elemenata u redu. */
    size_t Count() const { return count_; }

    /* Trenutni kapacitet (koliko elemenata staje bez prosirenja). */
    size_t Capacity() const { return capacity_; }

private:
    /* Udvostrucuje kapacitet i prepisuje elemente redom, od head-a, na pocetak novog niza. */
    bool Grow();

    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    char*  data_;      /* niz od capacity_ elemenata */
    size_t elemSize_;  /* velicina jednog elementa u bajtovima */
    size_t capacity_;  /* koliko elemenata staje u niz */
    size_t head_;      /* indeks elementa koji se sledeci cita */
    size_t tail_;      /* indeks na koji ide sledeci upis */
    size_t count_;     /* broj elemenata u redu */
};
