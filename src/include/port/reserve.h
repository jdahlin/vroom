/*
 * reserve.h: address space that is mapped only where it is touched.
 *
 * vcc's regions never move: a table, an arena or a stack is a fixed range,
 * so pointers into it stay good, and it is sized for the largest input
 * (gigabytes, MAP_NORESERVE).  Linux counts every mapping toward
 * RLIMIT_AS (ulimit -v), PROT_NONE and untouched pages included, so a
 * hello world "used" 330 GiB, and a 39-bit arm64 kernel (512 GiB of user
 * address space) or a container with a memory ulimit could not run vccd.
 *
 * vaddress_reserve(n) on Linux maps one page and claims [p, p + n) in a
 * zone of the address space the kernel does not place mappings in (between
 * the program and a 32nd of the top; the kernel maps top down from below
 * the stack, the program and its heap sit at two thirds).  A touch of an
 * unmapped page there is a SIGSEGV whose handler maps the chunk around it
 * (MAP_FIXED_NOREPLACE: two threads touching it at once cannot clobber
 * each other), chunks doubling per range from 64 KiB to 64 MiB.  So only
 * what a job touches counts, and nothing moves.
 *
 * A range ends when its first page is unmapped (port::memory_unmap(p, n), as callers
 * do today): when the zone is used up, ranges whose first page is gone are
 * taken again.  vaddress_drop(p, n) gives back pages inside a range (the
 * range stays; they are mapped again when touched).
 *
 * A system call given a page not touched yet fails with EFAULT (the
 * kernel does not fault for user buffers): read(2) into a reservation and
 * write(2) out of one go through vaddress_touch first.
 *
 * Elsewhere (macOS, which does not enforce RLIMIT_AS; the sanitizer
 * builds, whose shadow memory lies in that zone; VCC_VMREG_CHECK and _STATS)
 * it is a MAP_NORESERVE mmap.
 * Under gdb: handle SIGSEGV nostop noprint pass.
 */
#ifndef VCC_PORT_RESERVE_H
#define VCC_PORT_RESERVE_H

#include "port/memory.h"
#include <stddef.h>

namespace port
{

/* set while a PCH image's zone is on (port/image-zone.cpp): vaddress_reserve
   then takes its ranges from the zone, so that the image holds them */
extern void *(*vaddress_reserve_override)(size_t);

/* n bytes of zeroed, writable address space that never moves, NULL when
   the host gives none (errno set) */
void *vaddress_reserve(size_t n);
/* [p, p + n) mapped, for a system call: the kernel does not raise SIGSEGV
   for a buffer it reads or writes, read(2) and write(2) fail with EFAULT
   on a page that was not touched.  Nothing for memory outside the zone */
void vaddress_touch(const void *p, size_t n);
/* pages [p, p + n) of a reservation are given back and read as zero again */
void vaddress_drop(void *p, size_t n);

} // namespace port
#endif
