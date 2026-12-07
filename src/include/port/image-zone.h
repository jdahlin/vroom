/*
 * image-zone.h: the C++ front end's memory in one range at a fixed address
 * (doc/PLAN-pch.md P3), so a precompiled header's analysed state can be
 * written as a file and mapped back where it was.
 *
 * The zone holds a heap of size classes (image_alloc and its siblings,
 * which owned.h calls while the zone is active), the slots of the stable
 * arrays, and a table of root pointers.  It is one per process: only a
 * process that runs one job (vpp, a forked child) may make it.  Everything
 * that is not in the zone must be rebound by the loader; a pointer into the
 * zone stays good because the zone is mapped at the same address.
 */
#ifndef VCC_PORT_IMAGE_ZONE_H
#define VCC_PORT_IMAGE_ZONE_H

#include <bit>
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>

namespace port
{

inline constexpr uintptr_t IMAGE_ZONE_BASE = uintptr_t{0x200000000000};
inline constexpr size_t IMAGE_HEAP_BYTES = size_t{16} << 30;
inline constexpr size_t IMAGE_SLOT_BYTES = size_t{1} << 32;
inline constexpr unsigned IMAGE_SLOTS = 32;
inline constexpr unsigned IMAGE_ROOTS = 32;
/* the job regions of the C side (port/reserve.h's vaddress_reserve) */
inline constexpr size_t IMAGE_REGION_AREA_BYTES = size_t{2} << 40;
inline constexpr unsigned IMAGE_REGIONS = 256;
inline constexpr size_t IMAGE_ZONE_BYTES =
    IMAGE_HEAP_BYTES + IMAGE_SLOTS * IMAGE_SLOT_BYTES + IMAGE_REGION_AREA_BYTES;

/* an address of the zone's range, whether or not anything is mapped there */
inline bool image_zone_contains(const void *p)
{
    return std::bit_cast<uintptr_t>(p) - IMAGE_ZONE_BASE < IMAGE_ZONE_BYTES;
}

/* set once the zone is made or loaded; owned.h routes through it */
extern bool image_zone_on;

/* map the zone, empty.  false: the range is not free (or the host cannot) */
bool image_zone_create();
/* the allocator: false from image_zone_create means none of these may run */
void *image_alloc(size_t n);
void *image_calloc(size_t n, size_t size);
void *image_realloc(void *p, size_t n);
void image_free(void *p);
/* the usable bytes of a block of the zone's heap */
size_t image_usable_size(void *p);
/* the next slot of a stable array: 4 GiB of address space, mapped as it is
   used; slot k of a run is the same address in the image that reads it */
void *image_slot_next();
/* address space for a job region (vaddress_reserve while the zone is on):
   zeroed, never moves, in the image like everything else; null when full */
void *image_region_reserve(size_t n);
/* root pointers: what the image's reader starts from */
void image_root_set(unsigned i, void *p);
void *image_root_get(unsigned i);

/* write the zone to path (the used extents; 0: written).  `id` ties the file
   to the binary and the recipe. */
/* mixed into image_binary_id: what else the image depends on (a recipe) */
extern uint64_t image_id_salt;
int image_write(const char *path, uint64_t id);
/* map a written file back into a fresh zone: 0, or an errno-like code
   (ENOENT: no file; EINVAL: wrong id or a damaged file; EEXIST: the range
   is taken).  The zone is empty and unmapped after a failure. */
int image_load(const char *path, uint64_t id);
/* the executable's own state the prefix changed (its writable data and the
   main thread's thread-local block, against what they were when the zone was
   made): kept in the zone as a table under root IMAGE_ROOT_EXECUTABLE, which
   the loader applies after mapping.  Only words that differ are recorded. */
inline constexpr unsigned IMAGE_ROOT_EXECUTABLE = IMAGE_ROOTS - 1;
void image_capture_executable();
void image_restore_executable();
/* a source file read while the zone is on, mapped from the file rather
   than copied: the image lists it (root IMAGE_ROOT_FILES) instead of holding
   its bytes, and the loader maps it again at the same address after checking
   its size and mtime.  The text is followed by at least 64 zero bytes.
   nullptr: the zone is off, or the file cannot be mapped (read it). */
inline constexpr unsigned IMAGE_ROOT_FILES = IMAGE_ROOTS - 2;
const char *image_map_file(const char *path, size_t *size);
/* true in a process that mapped an image */
extern bool image_zone_loaded;

/* the id of this binary: ties an image to the build that wrote it */
uint64_t image_binary_id();

/* realloc of a block that is in the zone or from before it (malloc's) */
void *image_realloc_any(void *p, size_t n);

/* where the translation unit with a prefix writes its image at the
   prefix's end (empty: it writes none) */
void image_set_output(const char *path);
const char *image_output();

} // namespace port
#endif
