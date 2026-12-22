#pragma once

#include <winsock2.h>
#include <windows.h>
#include <stdint.h>

/*
 * Aplikativni protokol izmedju Client-a, Scheduler-a i Worker-a.
 *
 * Svaka poruka: [tip 1 B][duzina sadrzaja 4 B][sadrzaj]
 * Svi brojevi idu u mreznom redosledu bajtova (Big Endian).
 */

/* Podrazumevani portovi Scheduler-a. */
const unsigned short SCHEDULER_CLIENT_PORT = 5000;
const unsigned short SCHEDULER_WORKER_PORT = 5001;

/* Tipovi poruka. */
enum MessageType
{
    MSG_REGISTER = 1, /* Worker -> Scheduler, bez sadrzaja */
    MSG_TASK     = 2, /* Client -> Scheduler, Scheduler -> Worker */
    MSG_RESULT   = 3, /* Worker -> Scheduler, Scheduler -> Client */
    MSG_ACK      = 4, /* potvrda prijema, svi smerovi */
    MSG_SHUTDOWN = 5  /* Scheduler -> Worker, Client, bez sadrzaja */
};

/* Operacije koje zadatak moze da trazi. */
enum Operation
{
    OP_SUM = 1 /* zbir svih celih brojeva od start do end */
};

/* ---------- Strukture kakve program koristi (redosled bajtova racunara) ---------- */

struct Task
{
    uint32_t taskId;    /* dodeljuje Scheduler; Client salje 0 */
    uint8_t  operation; /* Operation */
    int64_t  start;
    int64_t  end;
};

struct Result
{
    uint32_t taskId;
    int64_t  value;
};

struct Ack
{
    uint8_t  ackedType; /* tip poruke koja se potvrdjuje */
    uint32_t taskId;    /* id zadatka na koji se odnosi (0 ako ga nema) */
};

/* Primljena poruka: tip i sadrzaj (koristi se samo polje koje odgovara tipu). */
struct Message
{
    uint8_t type;
    union
    {
        Task   task;
        Result result;
        Ack    ack;
    };
};

/* ---------- Strukture kakve idu kroz mrezu (bez dopune, Big Endian) ---------- */

#pragma pack(push, 1)
struct WireHeader
{
    uint8_t  type;
    uint32_t length; /* duzina sadrzaja posle zaglavlja */
};

struct WireTask
{
    uint32_t taskId;
    uint8_t  operation;
    uint64_t start;
    uint64_t end;
};

struct WireResult
{
    uint32_t taskId;
    uint64_t value;
};

struct WireAck
{
    uint8_t  ackedType;
    uint32_t taskId;
};
#pragma pack(pop)

/* ---------- Slanje i prijem ----------
 * Sve Send funkcije vracaju true ako je cela poruka poslata.
 * Ako na isti soket salje vise niti, pozivalac mora da drzi kriticnu sekciju tog soketa.
 */

/* Salje TASK: zadatak koji treba izracunati. */
bool ProtoSendTask(SOCKET s, const Task& task);

/* Salje RESULT: rezultat zadatka. */
bool ProtoSendResult(SOCKET s, const Result& result);

/* Salje ACK: potvrda da je poruka tipa ackedType primljena. */
bool ProtoSendAck(SOCKET s, uint8_t ackedType, uint32_t taskId);

/* Poruka bez sadrzaja: MSG_REGISTER ili MSG_SHUTDOWN. */
bool ProtoSendEmpty(SOCKET s, uint8_t type);

/* Prima jednu celu poruku.
   Vraca 1 ako je poruka primljena, 0 ako je druga strana zatvorila vezu,
   -1 kod greske ili neispravnog zaglavlja (nepoznat tip, pogresna duzina). */
int ProtoReceive(SOCKET s, Message* out);

/* Ime tipa poruke, za ispis. */
const char* ProtoTypeName(uint8_t type);

/* 64-bitna vrednost iz redosleda bajtova racunara u mrezni. */
uint64_t HostToNet64(uint64_t v);

/* 64-bitna vrednost iz mreznog redosleda bajtova u redosled racunara. */
uint64_t NetToHost64(uint64_t v);
