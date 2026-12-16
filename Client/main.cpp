/*
 * Client - konzolna aplikacija.
 *
 * Pokretanje:  Client.exe [ip_schedulera] [port]
 *              (podrazumevano 127.0.0.1, 5000)
 *
 * Unos:  SUM 1 1000   ili   SUM 1..1000
 *        q - kraj
 */
#include "Client.h"
#include "TaskInput.h"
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
    unsigned short port = SCHEDULER_CLIENT_PORT;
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

    if (!NetInit())
    {
        printf("Greska: WSAStartup.\n");
        return 1;
    }

    Client client;
    if (!client.Connect(ip, port))
    {
        printf("Greska: ne mogu da se povezem na Scheduler %s:%u (WSA %d).\n", ip, port, WSAGetLastError());
        NetCleanup();
        return 1;
    }
    printf("Povezan na Scheduler %s:%u.\n", ip, port);
    printf("Unesi zadatak (npr. SUM 1 1000 ili SUM 1..1000), ili q za kraj.\n");

    char line[128];
    for (;;)
    {
        printf("> ");
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL || line[0] == 'q' || line[0] == 'Q')
            break;

        Task task;
        if (!ParseTaskLine(line, &task))
        {
            if (line[0] != '\n')
                printf("Neispravan unos. Primer: SUM 1 1000\n");
            continue;
        }

        LARGE_INTEGER freq, t0, t1;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t0);

        uint32_t taskId = 0;
        int64_t value = 0;
        RequestStatus s = client.SendTask(task, &taskId, &value);

        QueryPerformanceCounter(&t1);
        double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

        if (s == REQUEST_OK)
            printf("Rezultat zadatka %u: %lld  (%.1f ms)\n", taskId, (long long)value, ms);
        else
        {
            printf(s == REQUEST_DISCONNECTED ? "Scheduler je prekinuo vezu.\n" : "Zadatak nije zavrsen.\n");
            break;
        }
    }

    client.Close();
    NetCleanup();
    printf("Client ugasen.\n");
    return 0;
}
