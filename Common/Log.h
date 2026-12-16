#pragma once

/*
 * Ispis poruka na konzolu, sa vremenom (sat:minut:sekund.milisekund).
 *
 * Ispis moze da se iskljuci (LogSetEnabled(false)), jer printf iz vise niti
 * znatno usporava program, a za stress test i merenja nam ne treba.
 * Cela linija se prvo slozi u lokalni bafer i ispise jednim pozivom,
 * pa se linije iz razlicitih niti ne mesaju.
 */

/* Ukljucuje ili iskljucuje ispis (podrazumevano ukljucen). */
void LogSetEnabled(bool enabled);

/* Da li je ispis ukljucen. */
bool LogIsEnabled();

/* Ispis kao printf, sa vremenom na pocetku i novim redom na kraju. */
void LogPrint(const char* format, ...);
