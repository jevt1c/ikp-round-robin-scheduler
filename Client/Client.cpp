#include "Client.h"
#include "Net.h"

#include <stdio.h>

Client::Client()
    : socket_(INVALID_SOCKET)
{
}

bool Client::Connect(const char* ip, unsigned short port)
{
    socket_ = NetConnect(ip, port);
    if (socket_ == INVALID_SOCKET)
        return false;
    NetSetNoDelay(socket_);
    return true;
}

void Client::Close()
{
    NetClose(socket_);
    socket_ = INVALID_SOCKET;
}

RequestStatus Client::Expect(uint8_t type, Message* m)
{
    int r = ProtoReceive(socket_, m);
    if (r == 0)
        return REQUEST_DISCONNECTED;
    if (r < 0)
    {
        printf("Greska pri prijemu (WSA %d).\n", WSAGetLastError());
        return REQUEST_ERROR;
    }
    if (m->type == MSG_SHUTDOWN)
        return REQUEST_DISCONNECTED;
    if (m->type != type)
    {
        printf("Ocekivana poruka %s, a stigla %s.\n", ProtoTypeName(type), ProtoTypeName(m->type));
        return REQUEST_ERROR;
    }
    return REQUEST_OK;
}

RequestStatus Client::SendTask(const Task& task, uint32_t* taskId, int64_t* value)
{
    Task t = task;
    t.taskId = 0; /* id dodeljuje Scheduler */
    if (!ProtoSendTask(socket_, t))
    {
        printf("Greska pri slanju (WSA %d).\n", WSAGetLastError());
        return REQUEST_ERROR;
    }

    /* 1. ACK(TASK): Scheduler je primio zadatak i dodelio mu id. */
    Message m;
    RequestStatus s = Expect(MSG_ACK, &m);
    if (s != REQUEST_OK)
        return s;
    if (m.ack.ackedType != MSG_TASK)
    {
        printf("Stigao ACK za %s umesto za TASK.\n", ProtoTypeName(m.ack.ackedType));
        return REQUEST_ERROR;
    }
    *taskId = m.ack.taskId;
    printf("Scheduler potvrdio prijem, id zadatka: %u. Ceka se rezultat...\n", *taskId);

    /* 2. RESULT: ovde Client stoji (blokiran u recv) dok zadatak ne bude izracunat. */
    s = Expect(MSG_RESULT, &m);
    if (s != REQUEST_OK)
        return s;
    if (m.result.taskId != *taskId)
    {
        printf("Stigao rezultat za zadatak %u umesto %u.\n", m.result.taskId, *taskId);
        return REQUEST_ERROR;
    }
    *value = m.result.value;

    /* 3. ACK(RESULT): potvrda Scheduler-u. Posle ovoga korisnik moze da unese novi zadatak. */
    if (!ProtoSendAck(socket_, MSG_RESULT, *taskId))
    {
        printf("ACK za rezultat nije poslat (WSA %d).\n", WSAGetLastError());
        return REQUEST_ERROR;
    }
    return REQUEST_OK;
}
