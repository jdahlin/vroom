#ifndef VCC_PORT_MEMORY_H
#define VCC_PORT_MEMORY_H
/*
 * Anonymous memory, the one place the code asks the host for pages:
 *
 *   memory_map(n)         zeroed pages, charged when touched; nullptr if none
 *   memory_map_lazy(n)    the same, committed when touched (port/reserve.h; the caller memory_touch-es before a system call)
 *   memory_map_at(at, n)  the same at `at`, if free; nullptr if not

 *   page_size()           the host's page size
 *   memory_unmap(p, n)    give them back (p and n as mapped)
 *   memory_reset(p, n)    the range zeroed and uncharged again, in place
 *   memory_forget(p, n)   the contents of any anonymous pages given up: uncharged, zero when read after all
 *   memory_accessible(p, n, yes)  the pages readable and writable, or neither (debugging)
 *   memory_advise_huge    hint: dense use, huge pages (a no-op where none)
 *   memory_residency(p, n, vec)  vec[k] & 1: page k of the range is in memory (debug reports)
 *   memory_read_own(from, to, n)  copies up to n bytes of this process's memory at `from` to `to`; the count read, 0 when
 *                         `from` is not mapped (an error, not a fault: incident reports of a crashed program's stack)
 *
 * File mappings are port/fd.h's file_map_read and port/file.h.
 */
#include <host/memory.h>
#endif
