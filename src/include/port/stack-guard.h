/* stack guard for the recursive parsers: deeply nested input ends the TU with
 * a fatal error instead of overflowing the stack (and,  * the server).  vstack_guard_low() is true once less than VSTACK_GUARD_RESERVE bytes of
 * this thread's stack are left; it costs a TLS load and a compare. */
#ifndef VCC_PORT_STACK_GUARD_H
#define VCC_PORT_STACK_GUARD_H
#include "port/cpu.h"
#include <bit>
#include <stdint.h>

inline constexpr auto VSTACK_GUARD_RESERVE = 128u << 10;

namespace port
{
/* (constinit: read without a call; GCC 14 cannot write the call to a module file) */
extern thread_local constinit uintptr_t stack_guard_limit;
void stack_guard_init();

inline int stack_guard_low()
{
    /* the frame, not a local's address: under Fil-C a local whose address
       is taken lives in the collected heap */
    if (!port::stack_guard_limit) [[unlikely]]
        port::stack_guard_init();
    return std::bit_cast<uintptr_t>(port::frame_address()) <
           port::stack_guard_limit;
}

} // namespace port
#endif
