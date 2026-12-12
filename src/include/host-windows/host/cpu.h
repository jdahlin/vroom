#ifndef VCC_HOST_CPU_H
#define VCC_HOST_CPU_H
/* port/cpu.h's functions for MSVC: its intrinsics. */
#include <stdint.h>
#include <windows.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#include <malloc.h>
#include <xmmintrin.h>
#endif

namespace port
{

/* the address the calling function returns to */
__forceinline void *return_address()
{
#if defined(_MSC_VER) && !defined(__clang__)
    return _ReturnAddress();
#else
    return __builtin_return_address(0);
#endif
}

/* the CPU's cycle counter: differences only, for --stats timings */
inline uint64_t cycle_counter()
{
#if defined(_MSC_VER) && !defined(__clang__)
    return __rdtsc();
#else
    return __builtin_ia32_rdtsc();
#endif
}

/* the start of the calling thread's information block (TEB) */
inline void *thread_pointer()
{
    return NtCurrentTeb();
}

/* the calling function's frame address */
__forceinline void *frame_address()
{
#if defined(_MSC_VER) && !defined(__clang__)
    return _AddressOfReturnAddress();
#else
    return __builtin_frame_address(0);
#endif
}

/* p will be read soon */
inline void prefetch(const void *p)
{
#if defined(_MSC_VER) && !defined(__clang__)
    _mm_prefetch(static_cast<const char *>(p), _MM_HINT_T0);
#else
    __builtin_prefetch(p);
#endif
}

/* the unqualified name of the function that calls the one whose default
   argument this is */
[[nodiscard]] constexpr const char *
caller_function(const char *name = __builtin_FUNCTION())
{
    return name;
}

} // namespace port

/* COUNT objects of type T on the calling function's stack */
#if defined(_MSC_VER) && !defined(__clang__)
#define VALLOCA(T, count) static_cast<T *>(_alloca(sizeof(T) * (count)))
#else
#define VALLOCA(T, count)                                                      \
    static_cast<T *>(__builtin_alloca(sizeof(T) * (count)))
#endif
#endif
