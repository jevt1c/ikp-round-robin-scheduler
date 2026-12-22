#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * HashMap: kljuc je 32-bitni ceo broj (id zadatka, id klijenta),
 * vrednost je pokazivac na strukturu koju cuva korisnik mape.
 *
 * Kolizije se resavaju ulancavanjem: svaki indeks (bucket) je jednostruka
 * lista cvorova. Kada broj elemenata predje 75% broja bucket-a, tabela se
 * udvostruci i svi cvorovi se rasporede ponovo (rehash).
 * Trazenje, dodavanje i brisanje su prosecno O(1).
 *
 * Mapa ne oslobadja vrednosti (one pripadaju korisniku), samo svoje cvorove.
 * Vrednost NULL nije dozvoljena, jer Get vraca NULL kada kljuc ne postoji.
 * Nije thread-safe: korisnik je stiti kriticnom sekcijom ili SRW lock-om.
 */
class HashMap
{
public:
    /* Funkcija koja se poziva za svaki element u ForEach. */
    typedef void (*Visitor)(uint32_t key, void* value, void* context);

    /* Prazna mapa; memoriju zauzima Init. */
    HashMap();

    /* Zauzima tabelu sa initialBuckets indeksa. */
    bool Init(size_t initialBuckets);

    /* Oslobadja sve cvorove i tabelu (ne i vrednosti). */
    void Destroy();

    /* Dodaje par (key, value), ili menja vrednost ako kljuc vec postoji.
       Vraca false ako je value NULL ili nema memorije. */
    bool Put(uint32_t key, void* value);

    /* Vraca vrednost za kljuc, ili NULL ako ga nema. */
    void* Get(uint32_t key) const;

    /* Uklanja kljuc i vraca njegovu vrednost (ili NULL ako ga nema). */
    void* Remove(uint32_t key);

    /* Poziva visitor za svaki element. Visitor ne sme da menja mapu. */
    void ForEach(Visitor visitor, void* context) const;

    /* Broj elemenata u mapi. */
    size_t Count() const { return count_; }

    /* Broj indeksa (bucket-a) u tabeli. */
    size_t BucketCount() const { return bucketCount_; }

private:
    struct Node
    {
        uint32_t key;
        void*    value;
        Node*    next;
    };

    /* Indeks u tabeli za kljuc. */
    size_t IndexOf(uint32_t key, size_t bucketCount) const;

    /* Udvostrucuje tabelu i premesta cvorove (bez novog malloc-a za cvorove). */
    bool Rehash();

    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;

    Node** buckets_;     /* niz glava lista */
    size_t bucketCount_;
    size_t count_;
};
