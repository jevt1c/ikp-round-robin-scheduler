#pragma once

#include <winsock2.h>
#include <windows.h>
#include <stdint.h>

#include "Protocol.h"

/*
 * Strukture koje Scheduler cuva o klijentima, zadacima i rezultatima.
 * (Worker ima svoju strukturu u WorkerList.h.)
 */

/* Jedan povezani Client. Cuva se u HashMap-i klijenata (kljuc: id). */
struct ClientEntry
{
    uint32_t         id;
    SOCKET           socket;
    CRITICAL_SECTION sendLock; /* na soket salju TK (ACK) i TR (RESULT) */
};

/* Zadatak koji je primljen, a rezultat jos nije stigao.
   Cuva se u HashMap-i zadataka (kljuc: id zadatka). */
struct TaskEntry
{
    Task     task;     /* id zadatka, operacija, start, end */
    uint32_t clientId; /* kome treba vratiti rezultat */
    uint32_t workerId; /* kome je dodeljen (0 dok ga TD ne posalje) */
};

/* Element reda rezultata: TW ga upisuje, TR ga salje klijentu. */
struct ResultItem
{
    uint32_t clientId;
    Result   result;
};
