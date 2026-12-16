/*
 * Worker - konzolna aplikacija.
 *
 * Pokretanje:  Worker.exe [ip_schedulera] [port] [broj_niti]
 *              (podrazumevano 127.0.0.1, 5001, 4)
 *
 * Komande (jedan taster, bez Enter-a):
 *   s - ispis stanja
 *   l - ukljuci/iskljuci ispis poruka
 *   q - uredno gasenje
 * Worker se gasi i sam kada Scheduler prekine vezu.
 */
#include "Worker.h"
#include "Net.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _MSC_VER
#include <crtdbg.h>
#endif

int main(int argc, char* argv[])
{
#ifdef _MSC_VER
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

    const char* ip = "127.0.0.1";
    unsigned short port = SCHEDULER_WORKER_PORT;
    int threads = DEFAULT_POOL_THREADS;

    if (argc > 1)
        ip = argv[1];
    if (argc > 2)
    {
        long v = strtol(argv[2], NULL, 10);
        if (v > 0 && v <= 65535)
            port = (unsigned short)v;
        else
            printf("Neispravan port '%s', koristi se %u.\n", argv[2], port);
    }
    if (argc > 3)
    {
        long v = strtol(argv[3], NULL, 10);
        if (v > 0 && v <= MAXIMUM_WAIT_OBJECTS)
            threads = (int)v;
        else
            printf("Broj niti mora biti 1..%d, koristi se %d.\n", MAXIMUM_WAIT_OBJECTS, threads);
    }

    if (!NetInit())
    {
        printf("Greska: WSAStartup.\n");
        return 1;
    }

    Worker worker;
    if (!worker.Start(ip, port, threads))
    {
        NetCleanup();
        return 1;
    }

    worker.Run();

    printf("Gasenje...\n");
    worker.Stop();
    NetCleanup();
    printf("Worker ugasen.\n");
    return 0;
}
