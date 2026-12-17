#include "StressRunner.h"
#include "Net.h"
#include "Protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Podaci jedne niti (jednog klijenta). */
struct ClientJob
{
    const StressConfig* config;
    int                 index;
    double*             latencies;   /* niz od tasksPerClient elemenata, puni ga nit */
    int                 done;        /* koliko je latencija upisano */
    long                ok;
    long                wrong;
    long                failed;
    bool                connectFailed;
    volatile LONG*      progress;    /* zajednicki brojac zavrsenih zadataka */
};

/* xorshift64: brz pseudo-slucajni generator. Svaka nit ima svoj, pa nema deljenog stanja. */
static uint64_t NextRandom(uint64_t* state)
{
    uint64_t x = *state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *state = x;
    return x;
}

/* Ceka poruku trazenog tipa. Vraca false ako veza pukne ili stigne nesto drugo. */
static bool Expect(SOCKET s, uint8_t type, Message* m)
{
    return ProtoReceive(s, m) == 1 && m->type == type;
}

static DWORD WINAPI ClientThread(LPVOID param)
{
    ClientJob* job = (ClientJob*)param;
    const StressConfig* cfg = job->config;

    SOCKET s = NetConnect(cfg->ip, cfg->port);
    if (s == INVALID_SOCKET)
    {
        job->connectFailed = true;
        job->failed = cfg->tasksPerClient;
        return 0;
    }
    NetSetNoDelay(s);

    uint64_t rng = 0x9E3779B97F4A7C15ull * (uint64_t)(job->index + 1); /* seme zavisi od rednog broja: ponovljivo */
    uint64_t span = (uint64_t)(cfg->maxEnd - cfg->minEnd) + 1;

    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);

    for (int i = 0; i < cfg->tasksPerClient; i++)
    {
        Task task;
        task.taskId = 0;
        task.operation = OP_SUM;
        task.start = 1;
        task.end = cfg->minEnd + (int64_t)(NextRandom(&rng) % span);
        int64_t expected = task.end * (task.end + 1) / 2;

        LARGE_INTEGER t0, t1;
        QueryPerformanceCounter(&t0);

        Message m;
        if (!ProtoSendTask(s, task) ||
            !Expect(s, MSG_ACK, &m) || m.ack.ackedType != MSG_TASK)
        {
            job->failed += cfg->tasksPerClient - i;
            break;
        }
        uint32_t id = m.ack.taskId;
        if (!Expect(s, MSG_RESULT, &m) || m.result.taskId != id || !ProtoSendAck(s, MSG_RESULT, id))
        {
            job->failed += cfg->tasksPerClient - i;
            break;
        }

        QueryPerformanceCounter(&t1);
        job->latencies[job->done++] = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

        if (m.result.value == expected)
            job->ok++;
        else
            job->wrong++;
        InterlockedIncrement(job->progress);
    }

    NetClose(s);
    return 0;
}

static int CompareDouble(const void* a, const void* b)
{
    double x = *(const double*)a, y = *(const double*)b;
    return (x > y) - (x < y);
}

/* Vrednost ispod koje je p procenata elemenata sortiranog niza. */
static double Percentile(const double* sorted, int n, double p)
{
    if (n == 0)
        return 0.0;
    int i = (int)(p / 100.0 * (n - 1) + 0.5);
    return sorted[i];
}

bool RunStress(const StressConfig& cfg, StressReport* report)
{
    memset(report, 0, sizeof(*report));

    int n = cfg.clients;
    ClientJob* jobs = (ClientJob*)calloc(n, sizeof(ClientJob));
    HANDLE* threads = (HANDLE*)calloc(n, sizeof(HANDLE));
    double* all = (double*)malloc(sizeof(double) * (size_t)n * cfg.tasksPerClient);
    if (jobs == NULL || threads == NULL || all == NULL)
    {
        free(jobs);
        free(threads);
        free(all);
        printf("Greska: nema memorije.\n");
        return false;
    }

    volatile LONG progress = 0;
    for (int i = 0; i < n; i++)
    {
        jobs[i].config = &cfg;
        jobs[i].index = i;
        jobs[i].latencies = all + (size_t)i * cfg.tasksPerClient; /* svaka nit dobija svoj deo niza */
        jobs[i].progress = &progress;
    }

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    int started = 0;
    for (; started < n; started++)
    {
        threads[started] = CreateThread(NULL, 0, ClientThread, &jobs[started], 0, NULL);
        if (threads[started] == NULL)
        {
            printf("Greska: CreateThread za klijenta %d (%lu).\n", started + 1, GetLastError());
            break;
        }
    }

    /* Ceka niti jednu po jednu (WaitForMultipleObjects prima najvise 64 handle-a),
       a dok ceka, svake sekunde ispise napredak. */
    long total = (long)started * cfg.tasksPerClient;
    for (int i = 0; i < started; i++)
    {
        while (WaitForSingleObject(threads[i], 1000) == WAIT_TIMEOUT)
            printf("  zavrseno %ld / %ld zadataka\n", InterlockedCompareExchange(&progress, 0, 0), total);
        CloseHandle(threads[i]);
    }

    QueryPerformanceCounter(&t1);
    report->totalSeconds = (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;

    /* Niti su gotove: rezultati se sabiraju bez zakljucavanja.
       Latencije se sabijaju na pocetak niza, pa se sortiraju zbog percentila. */
    int count = 0;
    double sum = 0.0;
    for (int i = 0; i < started; i++)
    {
        report->tasksOk += jobs[i].ok;
        report->tasksWrong += jobs[i].wrong;
        report->tasksFailed += jobs[i].failed;
        if (jobs[i].connectFailed)
            report->clientsFailed++;
        for (int k = 0; k < jobs[i].done; k++)
        {
            sum += jobs[i].latencies[k];
            all[count++] = jobs[i].latencies[k];
        }
    }
    report->tasksFailed += (long)(n - started) * cfg.tasksPerClient;

    qsort(all, count, sizeof(double), CompareDouble);
    if (count > 0)
    {
        report->latencyAvgMs = sum / count;
        report->latencyMinMs = all[0];
        report->latencyMaxMs = all[count - 1];
        report->latencyP50Ms = Percentile(all, count, 50);
        report->latencyP95Ms = Percentile(all, count, 95);
        report->latencyP99Ms = Percentile(all, count, 99);
    }

    free(all);
    free(threads);
    free(jobs);
    return true;
}
