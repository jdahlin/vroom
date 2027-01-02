/*
 * reserve.h: address space that is mapped only where it is touched.
 *
 * vcc's regions never move: a table, an arena or a stack is a fixed range,
 * so pointers into it stay good, and it is sized for the largest input
 * (gigabytes, MAP_NORESERVE).  Linux counts every mapping toward
 * RLIMIT_AS (ulimit -v), PROT_NONE and untouched pages included.
 *
 * vaddress_reserve(n) is a MAP_NORESERVE mmap where that costs nothing.
 * There is a second way on Linux, for a process with a limit on its address
 * space (ulimit -v), a kernel that counts every mapping as memory
 * (overcommit_memory 2), and from the first reservation that does not fit
 * (39 bits of address space with many threads).  Only then is a SIGSEGV
 * handler installed, so a debugger or Valgrind normally sees none.
 *
 * That way maps one page and claims [p, p + n) in a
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
 * Never on macOS, which does not enforce RLIMIT_AS, in the sanitizer
 * builds, whose shadow memory lies in that zone, or with
 * job_regions_checked.  Under gdb with a limit: handle SIGSEGV nostop noprint pass.
 *
 * Valgrind has 126 GiB for a program (3.22): what one compilation reserves,
 * 77 GiB for C with one thread, has to stay below that.
 */
#ifndef VCC_PORT_RESERVE_H
#define VCC_PORT_RESERVE_H

#include "port/memory.h"
#include <stddef.h>

namespace port
{

/* vtest --set regions.check=1 (job-regions.h); set before the first region is
   taken */
inline bool job_regions_checked = false;

/* n bytes of zeroed, writable address space that never moves, NULL when
   the host gives none (errno set) */
void *vaddress_reserve(size_t n);
/* [p, p + n) mapped, for a system call: the kernel does not raise SIGSEGV
   for a buffer it reads or writes, read(2) and write(2) fail with EFAULT
   on a page that was not touched.  Nothing for memory outside the zone */
void vaddress_touch(const void *p, size_t n);
/* pages [p, p + n) of a reservation are given back and read as zero again */
void vaddress_drop(void *p, size_t n);
/* the pages of the C library's heap that hold only freed blocks, given
   back: after a phase frees many small objects that the next one does not
   allocate in place of (a no-op where the library has no such call) */
void heap_freed_pages_drop();

} // namespace port
#endif
