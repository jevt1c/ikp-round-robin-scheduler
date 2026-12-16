#include "Protocol.h"
#include "Net.h"

uint64_t HostToNet64(uint64_t v)
{
    /* Nizih 32 bita idu na kraj, visih na pocetak, i svaka polovina se okrene htonl-om. */
    return ((uint64_t)htonl((uint32_t)(v & 0xFFFFFFFFu)) << 32) | htonl((uint32_t)(v >> 32));
}

uint64_t NetToHost64(uint64_t v)
{
    return HostToNet64(v); /* ista operacija u oba smera */
}

static void FillHeader(WireHeader* h, uint8_t type, uint32_t length)
{
    h->type = type;
    h->length = htonl(length);
}

bool ProtoSendTask(SOCKET s, const Task& task)
{
#pragma pack(push, 1)
    struct { WireHeader h; WireTask t; } msg;
#pragma pack(pop)
    FillHeader(&msg.h, MSG_TASK, sizeof(msg.t));
    msg.t.taskId = htonl(task.taskId);
    msg.t.operation = task.operation;
    msg.t.start = HostToNet64((uint64_t)task.start);
    msg.t.end = HostToNet64((uint64_t)task.end);
    return NetSendAll(s, (const char*)&msg, sizeof(msg)) == sizeof(msg);
}

bool ProtoSendResult(SOCKET s, const Result& result)
{
#pragma pack(push, 1)
    struct { WireHeader h; WireResult r; } msg;
#pragma pack(pop)
    FillHeader(&msg.h, MSG_RESULT, sizeof(msg.r));
    msg.r.taskId = htonl(result.taskId);
    msg.r.value = HostToNet64((uint64_t)result.value);
    return NetSendAll(s, (const char*)&msg, sizeof(msg)) == sizeof(msg);
}

bool ProtoSendAck(SOCKET s, uint8_t ackedType, uint32_t taskId)
{
#pragma pack(push, 1)
    struct { WireHeader h; WireAck a; } msg;
#pragma pack(pop)
    FillHeader(&msg.h, MSG_ACK, sizeof(msg.a));
    msg.a.ackedType = ackedType;
    msg.a.taskId = htonl(taskId);
    return NetSendAll(s, (const char*)&msg, sizeof(msg)) == sizeof(msg);
}

bool ProtoSendEmpty(SOCKET s, uint8_t type)
{
    WireHeader h;
    FillHeader(&h, type, 0);
    return NetSendAll(s, (const char*)&h, sizeof(h)) == sizeof(h);
}

/* Koliko bajtova sadrzaja mora da ima poruka datog tipa, ili -1 za nepoznat tip. */
static int ExpectedLength(uint8_t type)
{
    switch (type)
    {
    case MSG_REGISTER: return 0;
    case MSG_SHUTDOWN: return 0;
    case MSG_TASK:     return sizeof(WireTask);
    case MSG_RESULT:   return sizeof(WireResult);
    case MSG_ACK:      return sizeof(WireAck);
    default:           return -1;
    }
}

int ProtoReceive(SOCKET s, Message* out)
{
    WireHeader h;
    int r = NetRecvAll(s, (char*)&h, sizeof(h));
    if (r <= 0)
        return r == 0 ? 0 : -1;

    uint32_t length = ntohl(h.length);
    int expected = ExpectedLength(h.type);
    if (expected < 0 || length != (uint32_t)expected)
        return -1;

    out->type = h.type;
    if (length == 0)
        return 1;

    /* Najveci sadrzaj je WireTask, pa staje u ovaj bafer. */
    char payload[sizeof(WireTask)];
    r = NetRecvAll(s, payload, (int)length);
    if (r <= 0)
        return r == 0 ? 0 : -1;

    switch (h.type)
    {
    case MSG_TASK:
    {
        const WireTask* t = (const WireTask*)payload;
        out->task.taskId = ntohl(t->taskId);
        out->task.operation = t->operation;
        out->task.start = (int64_t)NetToHost64(t->start);
        out->task.end = (int64_t)NetToHost64(t->end);
        break;
    }
    case MSG_RESULT:
    {
        const WireResult* w = (const WireResult*)payload;
        out->result.taskId = ntohl(w->taskId);
        out->result.value = (int64_t)NetToHost64(w->value);
        break;
    }
    case MSG_ACK:
    {
        const WireAck* a = (const WireAck*)payload;
        out->ack.ackedType = a->ackedType;
        out->ack.taskId = ntohl(a->taskId);
        break;
    }
    }
    return 1;
}

const char* ProtoTypeName(uint8_t type)
{
    switch (type)
    {
    case MSG_REGISTER: return "REGISTER";
    case MSG_TASK:     return "TASK";
    case MSG_RESULT:   return "RESULT";
    case MSG_ACK:      return "ACK";
    case MSG_SHUTDOWN: return "SHUTDOWN";
    default:           return "UNKNOWN";
    }
}
