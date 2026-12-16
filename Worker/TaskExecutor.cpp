#include "TaskExecutor.h"

/* Koliko sabiranja izmedju dve provere zastavice za prekid (2^20). */
static const uint64_t CANCEL_CHECK_MASK = (1u << 20) - 1;

static ExecuteStatus Sum(int64_t start, int64_t end, const volatile long* cancel, int64_t* result)
{
    /* Sabira se u neoznacenom tipu: prekoracenje je tada definisano (racuna se po modulu 2^64),
       dok je kod oznacenog tipa nedefinisano ponasanje. */
    uint64_t sum = 0;
    if (start <= end)
    {
        uint64_t steps = 0;
        int64_t i = start;
        for (;;)
        {
            sum += (uint64_t)i;
            if (i == end)
                break; /* ne i <= end u uslovu petlje: za end = INT64_MAX petlja ne bi stala */
            i++;

            if ((++steps & CANCEL_CHECK_MASK) == 0 && cancel != 0 && *cancel != 0)
                return EXEC_CANCELLED;
        }
    }
    *result = (int64_t)sum;
    return EXEC_OK;
}

ExecuteStatus ExecuteTask(const Task& task, const volatile long* cancel, int64_t* result)
{
    switch (task.operation)
    {
    case OP_SUM:
        return Sum(task.start, task.end, cancel, result);
    default:
        *result = 0;
        return EXEC_UNKNOWN_OP;
    }
}
