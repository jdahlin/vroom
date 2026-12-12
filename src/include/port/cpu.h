/*
 * What vcc's own code asks of the host CPU and compiler that no standard
 * header provides: the caller's return address, stack allocation (VALLOCA),
 * the cycle counter, the thread pointer, the calling function's name and a
 * prefetch hint.  The host's implementation is include/host-posix/host/cpu.h
 * (compiler builtins) or include/host-windows/host/cpu.h (MSVC intrinsics);
 * they are the only callers of those builtins in vcc's own code.
 */
#ifndef VCC_PORT_CPU_H
#define VCC_PORT_CPU_H
#include <host/cpu.h>
#endif
