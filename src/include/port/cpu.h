/*
 * What vcc's own code asks of the host CPU and compiler that no standard
 * header provides: the caller's return address, stack allocation, the
 * cycle counter and a prefetch hint.  The only callers of these compiler
 * builtins in vcc's own code.
 */
#ifndef VCC_PORT_CPU_H
#define VCC_PORT_CPU_H

#include <stdint.h>

namespace port
{

/* the address the calling function returns to (always inlined, so it is
   the caller's frame that is asked, as __builtin_return_address(0) there) */
[[gnu::always_inline]] inline void *return_address()
{
    return __builtin_return_address(0);
}

/* the CPU's cycle counter: differences only, for --stats timings */
inline uint64_t cycle_counter()
{
    return __builtin_readcyclecounter();
}

/* p will be read soon */
inline void prefetch(const void *p)
{
    __builtin_prefetch(p);
}

} // namespace port

/* COUNT objects of type T on the calling function's stack, freed when it
   returns: a macro, since the storage belongs to the caller's frame */
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): alloca must run in the caller's frame
#define VALLOCA(T, count)                                                      \
    static_cast<T *>(__builtin_alloca(sizeof(T) * (count)))

#endif
