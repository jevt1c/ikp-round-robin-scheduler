#include "Log.h"

#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

/* Citaju je sve niti, a menja samo main nit; LONG + Interlocked je dovoljno. */
static volatile LONG g_logEnabled = 1;

void LogSetEnabled(bool enabled)
{
    InterlockedExchange(&g_logEnabled, enabled ? 1 : 0);
}

bool LogIsEnabled()
{
    /* Atomicno citanje (vrednost se ne menja: 0 se upisuje samo ako je vec 0). */
    return InterlockedCompareExchange(&g_logEnabled, 0, 0) != 0;
}

void LogPrint(const char* format, ...)
{
    if (!LogIsEnabled())
        return;

    SYSTEMTIME t;
    GetLocalTime(&t);

    char line[512];
    int n = _snprintf_s(line, sizeof(line), _TRUNCATE, "[%02u:%02u:%02u.%03u] ",
                        t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    if (n < 0)
        n = 0;

    va_list args;
    va_start(args, format);
    _vsnprintf_s(line + n, sizeof(line) - n, _TRUNCATE, format, args);
    va_end(args);

    /* Jedan poziv = jedna cela linija (puts sam dodaje novi red). */
    puts(line);
}
