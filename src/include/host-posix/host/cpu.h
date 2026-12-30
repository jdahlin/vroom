#ifndef VCC_HOST_CPU_H
#define VCC_HOST_CPU_H
/* port/cpu.h's functions for clang and gcc: the compilers' builtins. */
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
#if defined(__x86_64__)
    return __builtin_ia32_rdtsc(); // gcc has no __builtin_readcyclecounter
#elif defined(__aarch64__) && !defined(__clang__)
    uint64_t count; // (the counter that clang's builtin reads)
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(count));
    return count;
#else
    return __builtin_readcyclecounter();
#endif
}

/* the unqualified name of the function that calls the one whose default
   argument this is (std::source_location's function_name() is the whole
   signature; diagnostics and harnesses read the short name) */
[[nodiscard]] constexpr const char *
caller_function(const char *name = __builtin_FUNCTION())
{
    return name;
}

/* the thread pointer register (TPIDR_EL0, %fs:0): the start of the
   thread's TLS block on arm64, its end on x86-64 */
inline void *thread_pointer()
{
    return __builtin_thread_pointer();
}

/* the calling function's frame address (not a local's: under Fil-C a local
   whose address is taken lives in the collected heap) */
[[gnu::always_inline]] inline void *frame_address()
{
    return __builtin_frame_address(0);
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
