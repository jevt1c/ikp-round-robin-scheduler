#pragma once

#include <winsock2.h>
#include <windows.h>
#include <stdint.h>

#include "Protocol.h"

/* Ishod slanja jednog zadatka. */
enum RequestStatus
{
    REQUEST_OK,           /* stigao je rezultat */
    REQUEST_DISCONNECTED, /* Scheduler je zatvorio vezu ili javio SHUTDOWN */
    REQUEST_ERROR         /* greska na mrezi ili neocekivana poruka */
};

/*
 * Client: jednonitni i blokirajuci.
 *
 * SendTask salje TASK i ne vraca se dok ne stigne RESULT. Posto ima samo jednu nit,
 * korisnik ne moze da posalje novi zadatak dok prethodni nije zavrsen:
 * tako je ispunjen zahtev specifikacije da klijent ne salje vise zahteva pre odgovora.
 */
class Client
{
public:
    /* Klijent jos nije povezan. */
    Client();

    /* Povezuje se na Scheduler. Vraca false ako ne uspe. */
    bool Connect(const char* ip, unsigned short port);

    /* Tok: TASK -> ceka ACK(TASK) -> ceka RESULT -> salje ACK(RESULT).
       U *taskId upisuje id koji je dodelio Scheduler, a u *value rezultat. */
    RequestStatus SendTask(const Task& task, uint32_t* taskId, int64_t* value);

    /* Zatvara vezu. Bezbedno i ako veza ne postoji. */
    void Close();

private:
    /* Prima sledecu poruku i proverava da li je trazenog tipa. */
    RequestStatus Expect(uint8_t type, Message* m);

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    SOCKET socket_;
};
