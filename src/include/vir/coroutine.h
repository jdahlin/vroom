/*
 * coroutine.h: a function that can stop in the middle, made one that keeps
 * what it needs of itself in memory (SPEC-vir.md 8.9).
 */
#ifndef VCC_VIR_COROUTINE_H
#define VCC_VIR_COROUTINE_H

#include "vir/vir.h"

namespace vir
{

/* the memory of a coroutine, whose address is the function's first argument */
struct CoroutineFrame {
    /* where the number of state_size bytes, 1, 2 or 4, is that says where it goes
       on: 0 when nothing of it has run; the function's own code may keep other
       numbers there, below first_suspended */
    uint64_t state = 0;
    uint32_t state_size = 4;
    uint32_t first_suspended = 1;
    /* what is written there when it goes on */
    uint32_t running = 0;
    /* in: the bytes that are taken already; out: all of them */
    uint64_t size = 0;
    uint32_t align = 1;
};

/* f, canonical, with `suspend`s and right by vir::verify(..., true), without
   them: each returns, and what is needed behind it is in the frame.  The next
   call goes on there.  f's
   parameters are those of the call that runs.  False: a limit was reached */
bool coroutine_split(vir::Function *f, vir::CoroutineFrame &frame);

} // namespace vir
#endif
