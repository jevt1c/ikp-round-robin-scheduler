#include "TaskInput.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>

static const char* SkipSpaces(const char* p)
{
    while (*p != '\0' && isspace((unsigned char)*p))
        p++;
    return p;
}

/* Cita jedan ceo broj; *next pokazuje odmah iza njega. Vraca false ako broja nema ili je prevelik. */
static bool ReadNumber(const char* p, int64_t* value, const char** next)
{
    char* end = NULL;
    errno = 0;
    long long v = strtoll(p, &end, 10);
    if (end == p || errno == ERANGE)
        return false;
    *value = (int64_t)v;
    *next = end;
    return true;
}

bool ParseTaskLine(const char* line, Task* out)
{
    const char* p = SkipSpaces(line);

    /* Operacija: za sada samo SUM. */
    if (toupper((unsigned char)p[0]) != 'S' || toupper((unsigned char)p[1]) != 'U' ||
        toupper((unsigned char)p[2]) != 'M' || !isspace((unsigned char)p[3]))
        return false;
    p = SkipSpaces(p + 3);

    int64_t start, end;
    if (!ReadNumber(p, &start, &p))
        return false;

    /* Izmedju brojeva: razmak ili "..". */
    p = SkipSpaces(p);
    if (p[0] == '.' && p[1] == '.')
        p = SkipSpaces(p + 2);

    if (!ReadNumber(p, &end, &p))
        return false;

    /* Posle drugog broja sme biti samo razmak / novi red. */
    if (*SkipSpaces(p) != '\0')
        return false;

    out->taskId = 0;
    out->operation = OP_SUM;
    out->start = start;
    out->end = end;
    return true;
}
