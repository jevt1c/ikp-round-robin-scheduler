/*
 * Scheduler - konzolna aplikacija.
 *
 * Pokretanje:  Scheduler.exe [port_za_klijente] [port_za_workere]
 *              (podrazumevano 5000 i 5001)
 *
 * Komande (unos + Enter):
 *   s - ispis stanja (Worker-i, aktivni zadaci, redovi)
 *   l - ukljuci/iskljuci ispis poruka (za stress test se iskljucuje)
 *   q - uredno gasenje
 */
#include "Scheduler.h"
#include "Net.h"
#include "Log.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _MSC_VER
#include <crtdbg.h>
#endif

static unsigned short ParsePort(const char* text, unsigned short fallback)
{
    long v = strtol(text, NULL, 10);
    if (v <= 0 || v > 65535)
    {
        printf("Neispravan port '%s', koristi se %u.\n", text, fallback);
        return fallback;
    }
    return (unsigned short)v;
}

int main(int argc, char* argv[])
{
#ifdef _MSC_VER
    /* U Debug verziji CRT na kraju ispise memoriju koja nije oslobodjena. */
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

    unsigned short clientPort = SCHEDULER_CLIENT_PORT;
    unsigned short workerPort = SCHEDULER_WORKER_PORT;
    if (argc > 1)
        clientPort = ParsePort(argv[1], SCHEDULER_CLIENT_PORT);
    if (argc > 2)
        workerPort = ParsePort(argv[2], SCHEDULER_WORKER_PORT);

    if (!NetInit())
    {
        printf("Greska: WSAStartup.\n");
        return 1;
    }

    Scheduler scheduler;
    if (!scheduler.Start(clientPort, workerPort))
    {
        NetCleanup();
        return 1;
    }

    printf("Komande: s = stanje, l = ispis ukljucen/iskljucen, q = kraj\n");

    char line[64];
    while (fgets(line, sizeof(line), stdin) != NULL)
    {
        if (line[0] == 'q')
            break;
        if (line[0] == 's')
            scheduler.PrintStatus();
        else if (line[0] == 'l')
        {
            LogSetEnabled(!LogIsEnabled());
            printf("Ispis poruka: %s\n", LogIsEnabled() ? "ukljucen" : "iskljucen");
        }
    }

    printf("Gasenje...\n");
    scheduler.Stop();
    NetCleanup();
    printf("Scheduler ugasen.\n");
    return 0;
}
