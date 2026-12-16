/*
 * Testovi zajednicke biblioteke Common.
 * Svaki test ispisuje OK ili GRESKA; program vraca 0 samo ako su svi prosli.
 */
#include <stdio.h>
#include <stdint.h>

#include "RingBuffer.h"
#include "BlockingQueue.h"
#include "HashMap.h"
#include "ThreadPool.h"
#include "Net.h"
#include "Protocol.h"

static int g_failed = 0;

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            printf("    GRESKA: %s (linija %d)\n", #cond, __LINE__);          \
            g_failed++;                                                       \
            return;                                                           \
        }                                                                     \
    } while (0)

/* ---------------- RingBuffer ---------------- */

/* Pitanje sa vezbi 1: bafer od 10 int-ova, upisani 2, 3, 5, pa jedno citanje. */
static void TestRingBufferBasic()
{
    RingBuffer rb;
    CHECK(rb.Init(sizeof(int), 10));
    int values[] = { 2, 3, 5 };
    for (int i = 0; i < 3; i++)
        CHECK(rb.Push(&values[i]));

    int x = 0;
    CHECK(rb.Pop(&x) && x == 2);
    CHECK(rb.Count() == 2);
    CHECK(rb.Pop(&x) && x == 3);
    CHECK(rb.Pop(&x) && x == 5);
    CHECK(!rb.Pop(&x)); /* prazan */
    rb.Destroy();
    printf("  RingBuffer osnovno: OK\n");
}

/* Red prelazi preko kraja niza, pa se prosiruje: redosled mora ostati FIFO. */
static void TestRingBufferWrapAndGrow()
{
    RingBuffer rb;
    CHECK(rb.Init(sizeof(int), 4));
    int x;
    for (int i = 0; i < 3; i++) CHECK(rb.Push(&i));
    CHECK(rb.Pop(&x) && x == 0);
    CHECK(rb.Pop(&x) && x == 1);
    /* sada je head = 2; upis ide ukrug */
    for (int i = 3; i < 1000; i++) CHECK(rb.Push(&i));
    CHECK(rb.Capacity() >= 998);
    for (int i = 2; i < 1000; i++) CHECK(rb.Pop(&x) && x == i);
    CHECK(rb.Count() == 0);
    rb.Destroy();
    printf("  RingBuffer prelaz preko kraja i prosirenje: OK\n");
}

/* ---------------- HashMap ---------------- */

static void CountVisitor(uint32_t, void*, void* context)
{
    (*(size_t*)context)++;
}

static void TestHashMap()
{
    HashMap map;
    CHECK(map.Init(8));
    const uint32_t N = 100000;

    /* vrednost je kljuc + 1 upisan kao pokazivac (NULL nije dozvoljen) */
    for (uint32_t k = 0; k < N; k++)
        CHECK(map.Put(k, (void*)(uintptr_t)(k + 1)));
    CHECK(map.Count() == N);
    CHECK(map.BucketCount() * 3 >= map.Count() * 4); /* rehash je odrzao popunjenost <= 75% */

    for (uint32_t k = 0; k < N; k++)
        CHECK(map.Get(k) == (void*)(uintptr_t)(k + 1));
    CHECK(map.Get(N + 5) == NULL);

    /* izmena postojece vrednosti */
    CHECK(map.Put(7, (void*)(uintptr_t)777));
    CHECK(map.Get(7) == (void*)(uintptr_t)777);
    CHECK(map.Count() == N);

    /* brisanje parnih kljuceva */
    for (uint32_t k = 0; k < N; k += 2)
        CHECK(map.Remove(k) != NULL);
    CHECK(map.Count() == N / 2);
    CHECK(map.Get(2) == NULL);
    CHECK(map.Get(3) == (void*)(uintptr_t)4);
    CHECK(map.Remove(2) == NULL);

    size_t visited = 0;
    map.ForEach(CountVisitor, &visited);
    CHECK(visited == N / 2);

    map.Destroy();
    printf("  HashMap (100.000 kljuceva, rehash, brisanje): OK\n");
}

/* ---------------- BlockingQueue ---------------- */

/* Zadatak sa vezbi 2: dva proizvodjaca upisuju 1..10.000, potrosac sabira 20.000 brojeva. */
struct ProducerArgs { BlockingQueue* q; };

static DWORD WINAPI Producer(LPVOID p)
{
    BlockingQueue* q = ((ProducerArgs*)p)->q;
    for (int i = 1; i <= 10000; i++)
        q->Push(&i);
    return 0;
}

struct ConsumerArgs { BlockingQueue* q; long long sum; };

static DWORD WINAPI Consumer(LPVOID p)
{
    ConsumerArgs* a = (ConsumerArgs*)p;
    int x;
    for (int i = 0; i < 20000; i++)
    {
        if (!a->q->Pop(&x))
            return 1;
        a->sum += x;
    }
    return 0;
}

static void TestBlockingQueueProducerConsumer()
{
    BlockingQueue q;
    CHECK(q.Init(sizeof(int), 4)); /* mali pocetni kapacitet da bi se red prosirivao */

    ProducerArgs pa = { &q };
    ConsumerArgs ca = { &q, 0 };
    HANDLE h[3];
    h[0] = CreateThread(NULL, 0, Consumer, &ca, 0, NULL);
    h[1] = CreateThread(NULL, 0, Producer, &pa, 0, NULL);
    h[2] = CreateThread(NULL, 0, Producer, &pa, 0, NULL);
    WaitForMultipleObjects(3, h, TRUE, INFINITE);
    for (int i = 0; i < 3; i++) CloseHandle(h[i]);

    q.Destroy();
    CHECK(ca.sum == 100010000LL);
    printf("  BlockingQueue 2 proizvodjaca, 1 potrosac (zbir 100.010.000): OK\n");
}

static DWORD WINAPI WaitOnEmptyQueue(LPVOID p)
{
    int x;
    return ((BlockingQueue*)p)->Pop(&x) ? 1 : 0; /* posle Stop mora vratiti false */
}

static void TestBlockingQueueStop()
{
    BlockingQueue q;
    CHECK(q.Init(sizeof(int), 4));
    HANDLE h = CreateThread(NULL, 0, WaitOnEmptyQueue, &q, 0, NULL);
    Sleep(50);       /* nit je sada blokirana u Pop */
    q.Stop();
    DWORD w = WaitForSingleObject(h, 2000);
    DWORD code = 99;
    GetExitCodeThread(h, &code);
    CloseHandle(h);
    q.Destroy();
    CHECK(w == WAIT_OBJECT_0);
    CHECK(code == 0);
    printf("  BlockingQueue Stop budi nit koja ceka: OK\n");
}

/* ---------------- ThreadPool ---------------- */

struct PoolCounters { volatile LONG64 sum; volatile LONG done; };

static void AddJob(void* job, void* context)
{
    PoolCounters* c = (PoolCounters*)context;
    InterlockedAdd64(&c->sum, *(int*)job);
    InterlockedIncrement(&c->done);
}

static void TestThreadPool()
{
    PoolCounters c = { 0, 0 };
    ThreadPool pool;
    CHECK(pool.Init(4, sizeof(int), AddJob, &c));
    for (int i = 1; i <= 10000; i++)
        CHECK(pool.Submit(&i));

    while (c.done < 10000)
        Sleep(1);
    pool.Shutdown();

    CHECK(c.sum == 50005000LL);
    printf("  ThreadPool 4 niti, 10.000 poslova: OK\n");
}

/* ---------------- Net + Protocol ---------------- */

static void TestProtocolLoopback()
{
    SOCKET listenSock = NetCreateListenSocket(0); /* sistem bira slobodan port */
    CHECK(listenSock != INVALID_SOCKET);
    unsigned short port = NetGetLocalPort(listenSock);
    CHECK(port != 0);

    /* connect uspeva i pre accept-a: vezu uspostavi operativni sistem */
    SOCKET client = NetConnect("127.0.0.1", port);
    CHECK(client != INVALID_SOCKET);
    SOCKET server = accept(listenSock, NULL, NULL);
    CHECK(server != INVALID_SOCKET);

    Task t = { 42, OP_SUM, -5, 10000000000LL }; /* vrednost veca od 32 bita i negativna */
    CHECK(ProtoSendTask(client, t));
    CHECK(ProtoSendAck(server, MSG_TASK, 42));
    Result res = { 42, -1234567890123LL };
    CHECK(ProtoSendResult(server, res));
    CHECK(ProtoSendEmpty(client, MSG_REGISTER));

    Message m;
    CHECK(ProtoReceive(server, &m) == 1);
    CHECK(m.type == MSG_TASK && m.task.taskId == 42 && m.task.operation == OP_SUM);
    CHECK(m.task.start == -5 && m.task.end == 10000000000LL);

    CHECK(ProtoReceive(client, &m) == 1);
    CHECK(m.type == MSG_ACK && m.ack.ackedType == MSG_TASK && m.ack.taskId == 42);

    CHECK(ProtoReceive(client, &m) == 1);
    CHECK(m.type == MSG_RESULT && m.result.taskId == 42 && m.result.value == -1234567890123LL);

    CHECK(ProtoReceive(server, &m) == 1);
    CHECK(m.type == MSG_REGISTER);

    /* zatvaranje veze: druga strana dobija 0 */
    NetClose(client);
    CHECK(ProtoReceive(server, &m) == 0);

    NetClose(server);
    closesocket(listenSock);
    printf("  Protokol preko TCP-a (TASK, ACK, RESULT, REGISTER, zatvaranje): OK\n");
}

/* Velicine se proveravaju vec pri kompajliranju: bez pack(1) bile bi vece zbog dopune. */
static_assert(sizeof(WireHeader) == 5, "WireHeader mora imati 5 B");
static_assert(sizeof(WireTask) == 21, "WireTask mora imati 21 B");
static_assert(sizeof(WireResult) == 12, "WireResult mora imati 12 B");
static_assert(sizeof(WireAck) == 5, "WireAck mora imati 5 B");

static void TestWireSizes()
{
    CHECK(HostToNet64(0x0102030405060708ULL) == 0x0807060504030201ULL);
    printf("  Velicine poruka (pack(1)) i redosled bajtova: OK\n");
}

int main()
{
    printf("Testovi biblioteke Common\n\n");

    TestRingBufferBasic();
    TestRingBufferWrapAndGrow();
    TestHashMap();
    TestBlockingQueueProducerConsumer();
    TestBlockingQueueStop();
    TestThreadPool();
    TestWireSizes();

    if (!NetInit())
    {
        printf("  GRESKA: WSAStartup\n");
        return 1;
    }
    TestProtocolLoopback();
    NetCleanup();

    printf("\n%s\n", g_failed == 0 ? "Svi testovi su prosli." : "Neki testovi nisu prosli.");
    return g_failed == 0 ? 0 : 1;
}
