/*
 * stack-switch.h: work on a stack of the caller's, which it leaves and enters
 * again (image-zone.h: in another process, too).
 *
 * Boundary: the registers that a call keeps, and the stack.  A thread-local's
 * address must not be kept over a switch that another process returns from.
 */
#ifndef VCC_PORT_STACK_SWITCH_H
#define VCC_PORT_STACK_SWITCH_H

#include <stddef.h>

namespace port
{

/* where a side of the switch left: its stack pointer, the rest is there */
struct StackPlace {
    void *stack = nullptr;
};

/* leaves for `to`, and returns when something leaves for `from` */
void stack_switch(StackPlace &from, const StackPlace &to);

/* a place whose entering calls work(context), which never returns */
StackPlace stack_begin(void *low, size_t size, void (*work)(void *context),
                       void *context);

} // namespace port
#endif
