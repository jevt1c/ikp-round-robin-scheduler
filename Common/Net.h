#pragma once

#include <winsock2.h>
#include <windows.h>

/*
 * Pomocne funkcije za WinSock2 (TCP).
 *
 * TCP je tok bajtova: jedan send ne znaci jedan recv. Zato NetSendAll i
 * NetRecvAll ponavljaju send/recv dok ne prenesu tacno trazeni broj bajtova.
 */

/* WSAStartup(2.2). Poziva se jednom, na pocetku programa. */
bool NetInit();

/* WSACleanup. Poziva se jednom, na kraju programa, posle zatvaranja svih soketa. */
void NetCleanup();

/* Pravi TCP soket, vezuje ga za port na svim mreznim karticama (INADDR_ANY)
   i stavlja u listen. Za port 0 sistem bira slobodan port.
   Vraca INVALID_SOCKET ako ne uspe. */
SOCKET NetCreateListenSocket(unsigned short port);

/* Vraca lokalni port soketa (npr. kada je NetCreateListenSocket pozvan sa 0), ili 0 kod greske. */
unsigned short NetGetLocalPort(SOCKET s);

/* Pravi TCP soket i povezuje ga na ip:port. Vraca INVALID_SOCKET ako ne uspe. */
SOCKET NetConnect(const char* ip, unsigned short port);

/* Iskljucuje Nagle-ov algoritam (TCP_NODELAY): male poruke (ACK, TASK, RESULT)
   odmah idu na mrezu, umesto da cekaju da se skupi vise bajtova. */
bool NetSetNoDelay(SOCKET s);

/* Salje tacno len bajtova. Vraca len, ili SOCKET_ERROR. */
int NetSendAll(SOCKET s, const char* buf, int len);

/* Prima tacno len bajtova. Vraca len, 0 ako je druga strana zatvorila vezu,
   ili SOCKET_ERROR. */
int NetRecvAll(SOCKET s, char* buf, int len);

/* Najavi kraj slanja (shutdown SD_SEND) i zatvori soket. Bezbedno i za INVALID_SOCKET. */
void NetClose(SOCKET s);
