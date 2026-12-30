/*
 * The per-thread stack limit behind vstack_guard_low() (stack-guard.h).
 */
#include "port/stack-guard.h"
#include <host/stack.h>

namespace port
{

constinit thread_local uintptr_t stack_guard_limit;

void stack_guard_init()
{
    uintptr_t lo = host::stack_low();

    if (!lo) {
        port::stack_guard_limit = 1; /* unknown: never low */
        return;
    }
    port::stack_guard_limit = lo + VSTACK_GUARD_RESERVE;
}

} // namespace port
