#ifndef VCC_HOST_STACK_H
#define VCC_HOST_STACK_H
/* The thread's stack bounds, Windows: GetCurrentThreadStackLimits. */
#include <stddef.h>
#include <stdint.h>
#include <windows.h>

namespace port::host
{

inline uintptr_t stack_low()
{
    ULONG_PTR low, high;

    GetCurrentThreadStackLimits(&low, &high);
    return low;
}

/* the main thread's stack: the size the linker reserved (vcc links with /STACK:64 MB: cl's frames are larger than clang's) */
inline size_t main_stack_size()
{
    ULONG_PTR low, high;

    GetCurrentThreadStackLimits(&low, &high);
    return static_cast<size_t>(high - low);
}

} // namespace port::host
#endif
