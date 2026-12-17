#pragma once

#include <winsock2.h>
#include <windows.h>
#include <stdint.h>

/*
 * Stress test: vise istovremenih klijenata salje zadatke Scheduler-u.
 *
 * Svaka nit glumi jednog Client-a: ima svoju TCP vezu i postuje isti protokol
 * (TASK -> ACK -> RESULT -> ACK), dakle salje sledeci zadatak tek kad dobije rezultat.
 * Rezultat se proverava formulom n(n+1)/2, nezavisno od Worker-a koji racuna petljom.
 */

/* Podesavanja jednog pokretanja. */
struct StressConfig
{
    const char*    ip;
    unsigned short port;
    int            clients;        /* broj istovremenih klijenata (niti) */
    int            tasksPerClient; /* koliko zadataka salje svaki klijent */
    int64_t        minEnd;         /* zadatak je SUM 1..n, n nasumicno iz [minEnd, maxEnd] */
    int64_t        maxEnd;
};

/* Zbirni rezultati. */
struct StressReport
{
    long   tasksOk;        /* stigao tacan rezultat */
    long   tasksWrong;     /* stigao rezultat, ali netacan */
    long   tasksFailed;    /* veza pukla ili protokol nije tekao redom */
    long   clientsFailed;  /* klijenti koji nisu uspeli ni da se povezu */
    double totalSeconds;   /* od pokretanja prve do kraja poslednje niti */
    double latencyAvgMs;   /* vreme od slanja TASK do prijema RESULT */
    double latencyMinMs;
    double latencyMaxMs;
    double latencyP50Ms;   /* medijana */
    double latencyP95Ms;   /* 95% zadataka je bilo brze od ovoga */
    double latencyP99Ms;
};

/* Najvise klijenata: Scheduler prima najvise FD_SETSIZE - 1 = 255. */
const int STRESS_MAX_CLIENTS = 250;

/* Pokrece test i ceka kraj. Usput svake sekunde ispisuje napredak.
   Vraca false ako test nije mogao ni da pocne (memorija, niti). */
bool RunStress(const StressConfig& config, StressReport* report);
