/*
 * StressTest - alat za opterecivanje Scheduler-a (nije deo sistema, koristi se za testiranje).
 *
 * Pokretanje:
 *   StressTest.exe <klijenata> <zadataka_po_klijentu> <min_n> <max_n> [ip] [port]
 *
 * Svaki klijent salje zadatke SUM 1..n, sa n nasumicno izmedju min_n i max_n.
 * Primeri:
 *   StressTest.exe 100 100 1000 100000         mnogo kratkih zadataka (opterecuje Scheduler)
 *   StressTest.exe 20 10 100000000 300000000   malo dugih zadataka (opterecuje Worker-e)
 */
#include "StressRunner.h"
#include "Net.h"
#include "Protocol.h"

#include <stdio.h>
#include <stdlib.h>

static void PrintUsage()
{
    printf("Upotreba: StressTest.exe <klijenata> <zadataka_po_klijentu> <min_n> <max_n> [ip] [port]\n");
    printf("  klijenata: 1..%d, zadataka_po_klijentu >= 1, 1 <= min_n <= max_n <= 4000000000\n",
           STRESS_MAX_CLIENTS);
}

int main(int argc, char* argv[])
{
    if (argc < 5)
    {
        PrintUsage();
        return 1;
    }

    StressConfig cfg;
    cfg.clients = atoi(argv[1]);
    cfg.tasksPerClient = atoi(argv[2]);
    cfg.minEnd = _atoi64(argv[3]);
    cfg.maxEnd = _atoi64(argv[4]);
    cfg.ip = argc > 5 ? argv[5] : "127.0.0.1";
    cfg.port = argc > 6 ? (unsigned short)atoi(argv[6]) : SCHEDULER_CLIENT_PORT;

    /* max_n je ogranicen da zbir 1..n stane u int64 (n(n+1)/2 < 9.2 * 10^18). */
    if (cfg.clients < 1 || cfg.clients > STRESS_MAX_CLIENTS || cfg.tasksPerClient < 1 ||
        cfg.minEnd < 1 || cfg.maxEnd < cfg.minEnd || cfg.maxEnd > 4000000000LL || cfg.port == 0)
    {
        PrintUsage();
        return 1;
    }

    if (!NetInit())
    {
        printf("Greska: WSAStartup.\n");
        return 1;
    }

    printf("Stress test: %d klijenata x %d zadataka, SUM 1..n, n iz [%lld, %lld], Scheduler %s:%u\n",
           cfg.clients, cfg.tasksPerClient, (long long)cfg.minEnd, (long long)cfg.maxEnd, cfg.ip, cfg.port);

    StressReport r;
    bool ran = RunStress(cfg, &r);
    NetCleanup();
    if (!ran)
        return 1;

    long total = (long)cfg.clients * cfg.tasksPerClient;
    printf("\n==== Rezultat ====\n");
    printf("Zadataka:          %ld\n", total);
    printf("  tacnih:          %ld\n", r.tasksOk);
    printf("  netacnih:        %ld\n", r.tasksWrong);
    printf("  neuspelih:       %ld (klijenata koji nisu uspeli da se povezu: %ld)\n", r.tasksFailed, r.clientsFailed);
    printf("Ukupno vreme:      %.2f s\n", r.totalSeconds);
    printf("Propusnost:        %.1f zadataka/s\n", r.totalSeconds > 0 ? r.tasksOk / r.totalSeconds : 0.0);
    printf("Kasnjenje (ms):    prosek %.2f, min %.2f, medijana %.2f, p95 %.2f, p99 %.2f, max %.2f\n",
           r.latencyAvgMs, r.latencyMinMs, r.latencyP50Ms, r.latencyP95Ms, r.latencyP99Ms, r.latencyMaxMs);

    /* Jedna linija za tabelu u dokumentaciji (moze da se nalepi u Excel). */
    printf("\nCSV;%d;%d;%lld;%lld;%ld;%ld;%ld;%.2f;%.1f;%.2f;%.2f;%.2f;%.2f\n",
           cfg.clients, cfg.tasksPerClient, (long long)cfg.minEnd, (long long)cfg.maxEnd,
           r.tasksOk, r.tasksWrong, r.tasksFailed, r.totalSeconds,
           r.totalSeconds > 0 ? r.tasksOk / r.totalSeconds : 0.0,
           r.latencyAvgMs, r.latencyP50Ms, r.latencyP95Ms, r.latencyMaxMs);

    bool passed = r.tasksOk == total;
    printf("\n%s\n", passed ? "TEST PROSAO: svi rezultati su stigli i tacni su." : "TEST NIJE PROSAO.");
    return passed ? 0 : 2;
}
