/*
 * image-zone.h: what a process has made so far, in a file that another process
 * of the same program maps and goes on from.
 *
 * Purpose: memory at addresses that are the same in every process (the zone),
 * and the words of the program's own data that changed meanwhile.  What was
 * allocated in between (zone_open) is in the zone, and so is the stack that the
 * work runs on (stack-switch.h), so every pointer is right in the process that
 * maps it.
 * Boundary: knows nothing of what is made, or when a file is out of date: the
 * caller keeps what it needs to tell in `about`.
 * What makes it hold: the program is linked for a fixed address, and its malloc
 * asks zone_is_open (bin/v++/zone-malloc.cpp); nothing that is written points
 * to memory of this process alone (zone_write looks at every word).
 * Threads: one, until the file is written or mapped.
 * Linux on x86-64 and arm64; elsewhere, in a build with a sanitizer and in a
 * program that is not linked so, zone_possible is false.
 */
#ifndef VCC_PORT_IMAGE_ZONE_H
#define VCC_PORT_IMAGE_ZONE_H

#include <bit>
#include <stddef.h>
#include <stdint.h>

namespace port
{

inline constexpr uintptr_t zone_base = uintptr_t{1} << 45;
inline constexpr size_t zone_size = size_t{1} << 44;
/* the caller's own, at the beginning: what it finds again */
inline constexpr size_t zone_root_size = 1 << 16;
inline constexpr size_t zone_stack_size = size_t{16} << 20;

inline bool zone_has(const void *p)
{
    return std::bit_cast<uintptr_t>(p) - zone_base < zone_size;
}

/* set by the program's malloc: that it asks the zone */
inline bool zone_serves_malloc = false;
/* allocations come from the zone */
inline bool zone_is_open = false;

bool zone_possible();

/* the zone's addresses, for the one time of this process; false: taken */
[[nodiscard]] bool zone_map();
inline void *zone_root()
{
    return std::bit_cast<void *>(zone_base);
}
/* the low end of the stack */
inline void *zone_stack()
{
    return std::bit_cast<void *>(zone_base + zone_size - zone_stack_size);
}

/* the program's data is as it is before the work, and allocations are from
   the zone until zone_close */
void zone_open();
void zone_close();

/* for malloc and its kind.  Memory is zero.  A release, or a growth when the
   zone is closed, may be of memory that is in it: it stays there */
void *zone_allocate(size_t bytes);
void *zone_reallocate(void *p, size_t bytes);
void zone_release(void *p);
size_t zone_bytes_of(const void *p);
/* whole pages, for who maps its own (port/reserve.h); set by zone_map */
inline void *(*zone_reserve)(size_t bytes) = nullptr;

/* `about` and all that was made since zone_open, to a file in its place at
   once.  What the stack has is at `stack_used` and above.  Null, or what is
   wrong; the text lasts */
[[nodiscard]] const char *zone_write(const char *path, const void *about,
                                     size_t about_size, const void *stack_used);

/* ... `about` alone, where nothing can be written: it says why */
bool zone_refuse(const char *path, const void *about, size_t about_size);

/* A file of zone_write, opened: about its content, which is there until it is
   loaded or closed */
struct ZoneFile {
    const unsigned char *bytes = nullptr;
    size_t size = 0;
    int descriptor = -1;
    const void *about = nullptr;
    size_t about_size = 0;
};
[[nodiscard]] bool zone_file_open(const char *path, ZoneFile &file);
void zone_file_close(ZoneFile &file);
/* the zone and the program's data as they were; the file is closed.  false:
   nothing has changed */
[[nodiscard]] bool zone_load(ZoneFile &file);

} // namespace port
#endif
