/*
 * The guard functions of the Itanium ABI's thread-safe local statics
 * ([abi:once-ctor]): __cxa_guard_acquire, __cxa_guard_release and
 * __cxa_guard_abort.  MinGW gets them from libstdc++/libc++abi; the MSVC
 * target has no such library and its own scheme (_Init_thread_header) is not
 * the one vcc's lowering writes.
 *
 * The guard is 64 bits: byte 0 is nonzero once the object is initialized, byte
 * 1 is nonzero while one thread runs the initializer.  A thread that finds the
 * second byte set spins until the first is set or the second is cleared (the
 * initializer threw).  No wait on an OS object: the library needs nothing
 * outside itself.
 */
#include "runtime-internal.h"

int __cxa_guard_acquire(unsigned char *guard)
{
    for (;;) {
        if (__atomic_load_n(guard, __ATOMIC_ACQUIRE))
            return 0;
        unsigned char expected = 0;
        if (__atomic_compare_exchange_n(guard + 1, &expected, 1, 0,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
            if (__atomic_load_n(guard, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(guard + 1, 0, __ATOMIC_RELEASE);
                return 0;
            }
            return 1;
        }
    }
}

void __cxa_guard_release(unsigned char *guard)
{
    __atomic_store_n(guard, 1, __ATOMIC_RELEASE);
    __atomic_store_n(guard + 1, 0, __ATOMIC_RELEASE);
}

void __cxa_guard_abort(unsigned char *guard)
{
    __atomic_store_n(guard + 1, 0, __ATOMIC_RELEASE);
}
