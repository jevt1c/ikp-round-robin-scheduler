#pragma once

#include <stdint.h>

#include "Protocol.h"

/*
 * Izvrsavanje jednog zadatka (bez mreze i niti, da bi moglo zasebno da se testira).
 *
 * SUM se racuna petljom, a ne formulom n(n+1)/2: zadatak tako zaista trosi
 * procesorsko vreme, pa se raspodela opterecenja na Worker-e moze izmeriti.
 */

/* Ishod izvrsavanja. */
enum ExecuteStatus
{
    EXEC_OK,          /* rezultat je u *result */
    EXEC_UNKNOWN_OP,  /* nepoznata operacija; *result = 0 */
    EXEC_CANCELLED    /* *cancel je postao razlicit od 0 tokom racunanja */
};

/* Izvrsava zadatak. cancel moze biti NULL; ako nije, proverava se povremeno
   (na svakih ~1 000 000 sabiranja), da bi gasenje Worker-a bilo brzo i usred dugog zadatka.
   Ako je start > end, zbir je 0 (prazan opseg). */
ExecuteStatus ExecuteTask(const Task& task, const volatile long* cancel, int64_t* result);
