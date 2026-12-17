#include "Net.h"

#include <ws2tcpip.h>
#include <string.h>

bool NetInit()
{
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
}

void NetCleanup()
{
    WSACleanup();
}

SOCKET NetCreateListenSocket(unsigned short port)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return INVALID_SOCKET;

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);          /* port na mrezi ide u Big Endian */
    addr.sin_addr.s_addr = INADDR_ANY;    /* sve mrezne kartice */

    if (bind(s, (SOCKADDR*)&addr, sizeof(addr)) == SOCKET_ERROR ||
        listen(s, SOMAXCONN) == SOCKET_ERROR)
    {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

unsigned short NetGetLocalPort(SOCKET s)
{
    sockaddr_in addr;
    int len = sizeof(addr);
    if (getsockname(s, (SOCKADDR*)&addr, &len) == SOCKET_ERROR)
        return 0;
    return ntohs(addr.sin_port);
}

SOCKET NetConnect(const char* ip, unsigned short port)
{
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1)
        return INVALID_SOCKET;

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return INVALID_SOCKET;

    if (connect(s, (SOCKADDR*)&addr, sizeof(addr)) == SOCKET_ERROR)
    {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

bool NetSetNoDelay(SOCKET s)
{
    BOOL on = TRUE;
    return setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof(on)) == 0;
}

int NetSendAll(SOCKET s, const char* buf, int len)
{
    int sent = 0;
    while (sent < len)
    {
        int r = send(s, buf + sent, len - sent, 0);
        if (r == SOCKET_ERROR)
            return SOCKET_ERROR;
        sent += r;
    }
    return sent;
}

int NetRecvAll(SOCKET s, char* buf, int len)
{
    int got = 0;
    while (got < len)
    {
        int r = recv(s, buf + got, len - got, 0);
        if (r <= 0)
            return r; /* 0: druga strana zatvorila vezu, SOCKET_ERROR: greska */
        got += r;
    }
    return got;
}

void NetClose(SOCKET s)
{
    if (s == INVALID_SOCKET)
        return;
    shutdown(s, SD_SEND);
    closesocket(s);
}
