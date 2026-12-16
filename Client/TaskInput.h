#pragma once

#include <stdint.h>

#include "Protocol.h"

/*
 * Pretvaranje linije koju korisnik unese u zadatak.
 *
 * Prihvaceni oblici (velika i mala slova svejedno, razmaci slobodni):
 *   SUM 1 1000
 *   SUM 1..1000
 * Brojevi mogu biti negativni. start sme biti veci od end (zbir je tada 0).
 */

/* Vraca true i popunjava *out (taskId = 0, Scheduler ga dodeljuje) ako je linija ispravna. */
bool ParseTaskLine(const char* line, Task* out);
