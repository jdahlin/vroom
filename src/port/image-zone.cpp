/* image-zone.cpp: the zone of include/port/image-zone.h */
#include "port/fd.h"
#include "port/image-zone.h"

#ifdef __linux__

#include <elf.h>
#include <errno.h>
#include <link.h>
#include <sys/auxv.h>
#include <malloc.h>
#include <array>
#include <atomic>
#include <bit>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "common/digest.h"
#include "port/cpu.h"
#include "port/reserve.h"

extern "C" char __data_start, _end, __executable_start;

namespace port
{

bool image_zone_on = false;

namespace
{

constexpr uint64_t MAGIC = 0x3147414d49435056ull; /* "VPCIMAG1" */
constexpr size_t PAGE = 4096;
constexpr size_t CHUNK = size_t{64} << 20;
constexpr unsigned SMALL_CLASSES = 129; /* 16 .. 2048 by 16 */
constexpr unsigned CLASSES = SMALL_CLASSES + 40;
constexpr size_t BLOCK_HEADER = 16;

struct Region {
    uint64_t address, size;
};

/* page 0 of the zone: its own state, so the image carries it */
struct ZoneHeader {
    uint64_t magic;
    uint64_t id;
    uintptr_t bump;       /* the next unallocated byte of the heap */
    uintptr_t mapped_end; /* the heap is mapped up to here */
    uint32_t slots_used;
    uint32_t mapped_slots;
    std::array<void *, CLASSES> free_lists;
    std::array<void *, IMAGE_ROOTS> roots;
    uintptr_t region_bump;
    uint32_t region_count;
    std::array<Region, IMAGE_REGIONS> regions;
    size_t bytes_live;
};

struct FreeBlock {
    FreeBlock *next;
};

/* the zone sits at a fixed address: the one place an integer is an address
   and an address an integer */
template <class T = void> T *pointer_at(uintptr_t address)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the zone's fixed address
    return reinterpret_cast<T *>(address);
}

uintptr_t address_of(const void *p)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): an address as an integer
    return reinterpret_cast<uintptr_t>(p);
}

ZoneHeader *header()
{
    return pointer_at<ZoneHeader>(IMAGE_ZONE_BASE);
}

size_t round_up(size_t x, size_t to)
{
    return (x + to - 1) & ~(to - 1);
}

/* the class of a request and the block size it gets */
unsigned class_of(size_t n, size_t *block)
{
    if (n <= 2048) {
        auto k = static_cast<unsigned>((n + 15) / 16);
        if (k == 0)
            k = 1;
        *block = size_t{k} * 16;
        return k;
    }
    auto bits = static_cast<unsigned>(std::bit_width(uint64_t{n - 1}));
    *block = size_t{1} << bits;
    return SMALL_CLASSES - 12 + bits; /* 2^12 = 4096 is the first */
}

bool map_range(uintptr_t at, size_t n)
{
    void *got = mmap(
        pointer_at(at), n, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (got == MAP_FAILED)
        return false;
    if (got != pointer_at(at)) {
        munmap(got, n);
        return false;
    }
    return true;
}

uintptr_t heap_start()
{
    return IMAGE_ZONE_BASE + 4 * PAGE; /* the header may span them */
}

uintptr_t slots_start()
{
    return IMAGE_ZONE_BASE + IMAGE_HEAP_BYTES;
}

uintptr_t regions_start()
{
    return slots_start() + IMAGE_SLOTS * IMAGE_SLOT_BYTES;
}

/* the used part of [at, at + size): up to the last resident page (regions
   and slots are written front to back) */
size_t resident_bytes(uintptr_t at, size_t size)
{
    static std::array<unsigned char, (size_t{1} << 30) / PAGE> resident;
    size_t last = 0;
    for (size_t chunk = 0; chunk < size; chunk += size_t{1} << 30) {
        size_t n = size - chunk;
        if (n > (size_t{1} << 30))
            n = size_t{1} << 30;
        if (mincore(pointer_at(at + chunk), n, resident.data()))
            return size;
        for (size_t page = n / PAGE; page-- > 0;)
            if (resident[page] & 1) {
                last = chunk + (page + 1) * PAGE;
                break;
            }
    }
    return last;
}

} // namespace

static char *data_at_start;
static char *tls_at_start;
static size_t tls_bytes;
static const char *tls_block;

/* the executable's own thread-local block (x86-64 and arm64 variants), main thread */
static void tls_locate()
{
    for (const ElfW(Phdr) *ph =
             pointer_at<const ElfW(Phdr)>(getauxval(AT_PHDR)),
                          *end = ph + getauxval(AT_PHNUM);
         ph < end; ph++)
        if (ph->p_type == PT_TLS) {
#if defined(__x86_64__)
            size_t size = (ph->p_memsz + ph->p_align - 1) & ~(ph->p_align - 1);
            tls_block =
                static_cast<const char *>(port::thread_pointer()) - size;
#else
            tls_block = static_cast<const char *>(port::thread_pointer()) + 16;
#endif
            tls_bytes = ph->p_memsz;
        }
}

/* the executable's data and thread-local block as they are now: the base
   that the capture and the restore compare with */
static void snapshot_executable()
{
    auto data_bytes = static_cast<size_t>(&_end - &__data_start);
    data_at_start =
        static_cast<char *>(mmap(nullptr, data_bytes, PROT_READ | PROT_WRITE,
                                 MAP_PRIVATE | MAP_ANON, -1, 0));
    if (data_at_start != MAP_FAILED)
        memcpy(data_at_start, &__data_start, data_bytes);
    tls_locate();
    tls_at_start =
        static_cast<char *>(mmap(nullptr, tls_bytes + 1, PROT_READ | PROT_WRITE,
                                 MAP_PRIVATE | MAP_ANON, -1, 0));
    if (tls_bytes && tls_at_start != MAP_FAILED)
        memcpy(tls_at_start, tls_block, tls_bytes);
}

bool image_zone_loaded;

namespace
{
struct ExecutablePatch {
    uint64_t where; /* offset in the data or TLS block; top bit: TLS */
    uint64_t value;
};
constexpr uint64_t PATCH_TLS = uint64_t{1} << 63;
/* a word that holds an address of the stack is the process's own */
bool stack_address(uint64_t v)
{
    return v > 0x7ff000000000 && v < 0x800000000000;
}
} // namespace

void image_capture_executable()
{
    auto data_bytes = static_cast<size_t>(&_end - &__data_start);
    auto changed = [](const char *then, const char *now) {
        uint64_t v;
        memcpy(&v, now, 8);
        return memcmp(then, now, 8) && !stack_address(v);
    };
    size_t n = 0;
    for (size_t i = 0; i + 8 <= data_bytes; i += 8)
        if (changed(data_at_start + i, &__data_start + i))
            n++;
    for (size_t i = 0; i + 8 <= tls_bytes; i += 8)
        if (changed(tls_at_start + i, tls_block + i))
            n++;
    auto *t = static_cast<ExecutablePatch *>(
        image_alloc((n + 1) * sizeof(ExecutablePatch)));
    size_t k = 1;
    for (size_t i = 0; i + 8 <= data_bytes; i += 8)
        if (changed(data_at_start + i, &__data_start + i)) {
            t[k].where = i;
            memcpy(&t[k].value, &__data_start + i, 8);
            k++;
        }
    for (size_t i = 0; i + 8 <= tls_bytes; i += 8)
        if (changed(tls_at_start + i, tls_block + i)) {
            t[k].where = i | PATCH_TLS;
            memcpy(&t[k].value, tls_block + i, 8);
            k++;
        }
    t[0].where = n;
    image_root_set(IMAGE_ROOT_EXECUTABLE, t);
}

void image_restore_executable()
{
    const auto *t = static_cast<const ExecutablePatch *>(
        image_root_get(IMAGE_ROOT_EXECUTABLE));
    if (!t)
        return;
    /* a word the loading process changed itself since it started (the
       driver's own job state) is kept; the others are the prefix's */
    for (size_t k = 1; k <= t[0].where; k++) {
        size_t at = t[k].where & ~PATCH_TLS;
        char *now = &__data_start + at;
        const char *base = data_at_start + at;
        if (t[k].where & PATCH_TLS) {
            now = const_cast<char *>(tls_block) + at;
            base = tls_at_start + at;
        }
        if (!memcmp(now, base, 8))
            memcpy(now, &t[k].value, 8);
    }
}

bool image_zone_create()
{
    if (image_zone_on)
        return true;
    snapshot_executable();
    if (!map_range(IMAGE_ZONE_BASE, CHUNK))
        return false;
    ZoneHeader *h = header();
    h->magic = MAGIC;
    h->bump = heap_start();
    h->region_bump = regions_start();
    h->mapped_end = IMAGE_ZONE_BASE + CHUNK;
    image_zone_on = true;
    vaddress_reserve_override = image_region_reserve;
    return true;
}

static void *alloc_nolock(size_t n)
{
    ZoneHeader *h = header();
    size_t block;
    if (n > IMAGE_HEAP_BYTES)
        return nullptr;
    unsigned k = class_of(n, &block);

    if (auto *f = static_cast<FreeBlock *>(h->free_lists[k])) {
        h->free_lists[k] = f->next;
        return f;
    }
    uintptr_t at = h->bump;
    uintptr_t end = at + BLOCK_HEADER + block;
    if (end > IMAGE_ZONE_BASE + IMAGE_HEAP_BYTES)
        return nullptr;
    if (end > h->mapped_end) {
        size_t more = round_up(end - h->mapped_end, CHUNK);
        if (!map_range(h->mapped_end, more))
            return nullptr;
        h->mapped_end += more;
    }
    h->bump = end;
    auto *head = pointer_at<size_t>(at);
    head[0] = block;
    head[1] = k;
    return pointer_at(at + BLOCK_HEADER);
}

/* the zone's allocator is shared with the interposed malloc (image-malloc.cpp),
   so other threads may call it */
static void *realloc_nolock(void *p, size_t n);
static void free_nolock(void *p);
static std::atomic_flag zone_lock = ATOMIC_FLAG_INIT;
struct ZoneLock {
    ZoneLock()
    {
        while (zone_lock.test_and_set(std::memory_order_acquire))
            ;
    }
    ~ZoneLock()
    {
        zone_lock.clear(std::memory_order_release);
    }
};
void *image_alloc(size_t n)
{
    ZoneLock lock;
    return alloc_nolock(n);
}
void image_free(void *p)
{
    ZoneLock lock;
    free_nolock(p);
}
void *image_realloc(void *p, size_t n)
{
    ZoneLock lock;
    return realloc_nolock(p, n);
}
size_t image_usable_size(void *p)
{
    return static_cast<size_t *>(p)[-2];
}
void *image_calloc(size_t n, size_t size)
{
    size_t bytes = n * size;
    void *p = image_alloc(bytes);
    if (p)
        memset(p, 0, bytes);
    return p;
}

static void free_nolock(void *p)
{
    if (!p)
        return;
    auto *head = static_cast<size_t *>(
        static_cast<void *>(static_cast<char *>(p) - BLOCK_HEADER));
    auto *f = static_cast<FreeBlock *>(p);
    ZoneHeader *h = header();
    auto k = static_cast<unsigned>(head[1]);

    f->next = static_cast<FreeBlock *>(h->free_lists[k]);
    h->free_lists[k] = f;
}

static void *realloc_nolock(void *p, size_t n)
{
    if (!p)
        return alloc_nolock(n);
    auto *head = static_cast<size_t *>(
        static_cast<void *>(static_cast<char *>(p) - BLOCK_HEADER));
    size_t have = head[0];

    if (n <= have)
        return p;
    void *q = alloc_nolock(n);
    if (!q)
        return nullptr;
    memcpy(q, p, have);
    free_nolock(p);
    return q;
}

void *image_slot_next()
{
    ZoneLock lock;
    ZoneHeader *h = header();

    if (h->slots_used >= IMAGE_SLOTS)
        return nullptr;
    uintptr_t at = slots_start() + size_t{h->slots_used} * IMAGE_SLOT_BYTES;
    if (!map_range(at, IMAGE_SLOT_BYTES))
        return nullptr;
    h->slots_used++;
    return pointer_at(at);
}

void *image_region_reserve(size_t n)
{
    ZoneLock lock;
    ZoneHeader *h = header();

    n = round_up(n, PAGE);
    if (h->region_count >= IMAGE_REGIONS ||
        h->region_bump + n > regions_start() + IMAGE_REGION_AREA_BYTES)
        return nullptr;
    if (!map_range(h->region_bump, n))
        return nullptr;
    void *p = pointer_at(h->region_bump);
    h->regions[h->region_count++] = {.address = h->region_bump, .size = n};
    h->region_bump += n;
    return p;
}

namespace
{
struct MappedFile {
    MappedFile *next;
    uintptr_t address;
    uint64_t size;
    int64_t mtime_seconds, mtime_nanoseconds;
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): the path follows the record
    char path[];
};

/* the file at `at`, then zero pages to the padding: true when mapped */
bool map_file_at(int fd, uintptr_t at, uint64_t size)
{
    size_t file_pages = round_up(size, PAGE);
    size_t all = round_up(size + 64, PAGE);
    if (file_pages) {
        void *got = mmap(pointer_at(at), file_pages, PROT_READ,
                         MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd, 0);
        if (got != pointer_at(at)) {
            if (got != MAP_FAILED)
                munmap(got, file_pages);
            return false;
        }
    }
    if (all > file_pages && !map_range(at + file_pages, all - file_pages)) {
        if (file_pages)
            munmap(pointer_at(at), file_pages);
        return false;
    }
    return true;
}
} // namespace

const char *image_map_file(const char *path, size_t *size)
{
    if (!image_zone_on)
        return nullptr;
    std::array<char, 4096> full;
    if (!port::path_real(path, full.data()))
        return nullptr;
    int fd = port::fd_open(full.data(), port::OPEN_READ | port::OPEN_CLOEXEC);
    port::FileStat st;
    if (fd < 0)
        return nullptr;
    if (port::fd_stat(fd, &st) || !port::mode_is_regular(st.st_mode) ||
        static_cast<uint64_t>(st.st_size) >= UINT32_MAX - 16) {
        port::fd_close(fd);
        return nullptr;
    }
    auto n = static_cast<uint64_t>(st.st_size);
    size_t length = strlen(full.data());
    auto *f =
        static_cast<MappedFile *>(image_alloc(sizeof(MappedFile) + length + 1));
    ZoneHeader *h = header();
    size_t all = round_up(n + 16, PAGE);
    uintptr_t at;
    {
        ZoneLock lock;
        at = h->region_bump;
        if (!f || at + all > regions_start() + IMAGE_REGION_AREA_BYTES) {
            port::fd_close(fd);
            return nullptr;
        }
        h->region_bump += all;
    }
    bool mapped = map_file_at(fd, at, n);
    port::fd_close(fd);
    if (!mapped) {
        image_free(f);
        return nullptr;
    }
    f->address = at;
    f->size = n;
    f->mtime_seconds = st.st_mtim.tv_sec;
    f->mtime_nanoseconds = st.st_mtim.tv_nsec;
    memcpy(f->path, full.data(), length + 1);
    {
        ZoneLock lock;
        f->next = static_cast<MappedFile *>(h->roots[IMAGE_ROOT_FILES]);
        h->roots[IMAGE_ROOT_FILES] = f;
    }
    *size = n;
    return pointer_at<const char>(at);
}

void image_root_set(unsigned i, void *p)
{
    header()->roots[i] = p;
}

void *image_root_get(unsigned i)
{
    return header()->roots[i];
}

static uint64_t image_code_id();
uint64_t image_id_salt;

uint64_t image_binary_id()
{
    return image_code_id() ^ image_id_salt;
}

static uint64_t image_code_id()
{
    /* the bytes of this binary's code are its identity: hashed once */
    static uint64_t id;
    if (id)
        return id;
    int fd =
        port::fd_open("/proc/self/exe", port::OPEN_READ | port::OPEN_CLOEXEC);
    port::FileStat st;
    if (fd < 0 || port::fd_stat(fd, &st)) {
        if (fd >= 0)
            port::fd_close(fd);
        return 1;
    }
    void *m = mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ,
                   MAP_PRIVATE, fd, 0);
    port::fd_close(fd);
    if (m == MAP_FAILED)
        return 1;
    id = common::digest_xxh3(m, static_cast<size_t>(st.st_size)) | 1;
    munmap(m, static_cast<size_t>(st.st_size));
    return id;
}

/* ---- the file --------------------------------------------------------- */

namespace
{
/* file: [FileHeader][extent table][page-aligned extents]; the extents are
   the zone's mapped, nonzero ranges: the heap's front, then each slot's */
struct Extent {
    uint64_t address;
    uint64_t length;
    uint64_t offset;
};
struct FileHeader {
    uint64_t magic;
    uint64_t id;
    uint64_t extents;
    uint64_t reserved;
};
constexpr unsigned MAX_EXTENTS = 512;
constexpr size_t TABLE_BYTES = 4 * PAGE;
} // namespace

namespace
{
unsigned used_extents(Extent *extents)
{
    ZoneHeader *h = header();
    unsigned n = 0;
    extents[n++] = {.address = IMAGE_ZONE_BASE,
                    .length = round_up(h->bump - IMAGE_ZONE_BASE, PAGE),
                    .offset = 0};
    for (uint32_t i = 0; i < h->slots_used; i++) {
        uintptr_t at = slots_start() + size_t{i} * IMAGE_SLOT_BYTES;
        extents[n++] = {.address = at,
                        .length = resident_bytes(at, IMAGE_SLOT_BYTES),
                        .offset = 0};
    }
    for (uint32_t i = 0; i < h->region_count && n < MAX_EXTENTS; i++)
        extents[n++] = {
            .address = h->regions[i].address,
            .length = resident_bytes(h->regions[i].address, h->regions[i].size),
            .offset = 0};
    return n;
}
} // namespace

static bool page_is_hole(const char *page, uintptr_t address,
                         const uint8_t *skip)
{
    if (address >= IMAGE_ZONE_BASE &&
        address < IMAGE_ZONE_BASE + IMAGE_HEAP_BYTES) {
        uintptr_t k = (address - IMAGE_ZONE_BASE) / PAGE;
        if (skip[k / 8] & (1u << (k % 8)))
            return true;
    }
    const auto *w =
        static_cast<const uint64_t *>(static_cast<const void *>(page));
    uint64_t any = 0;
    for (size_t i = 0; i < PAGE / 8; i++)
        any |= w[i];
    return any == 0;
}

static std::array<char, 4096> output_path;

void image_set_output(const char *path)
{
    snprintf(output_path.data(), output_path.size(), "%s", path);
}

const char *image_output()
{
    if (!output_path[0])
        return nullptr;
    return output_path.data();
}

int image_write(const char *path, uint64_t id)
{
    ZoneHeader *h = header();
    std::array<Extent, MAX_EXTENTS> extents;
    h->id = id;
    unsigned n = used_extents(extents.data());
    size_t table = round_up(sizeof(FileHeader) + n * sizeof(Extent), PAGE);
    size_t at = table;
    for (unsigned i = 0; i < n; i++) {
        extents[i].offset = at;
        at += extents[i].length;
    }
    std::array<char, 4200> temporary;
    snprintf(temporary.data(), temporary.size(), "%s.tmp%d", path,
             port::process_id());
    int fd = port::fd_open(temporary.data(),
                           port::OPEN_WRITE | port::OPEN_CREATE |
                               port::OPEN_TRUNC | port::OPEN_CLOEXEC,
                           0644);
    if (fd < 0)
        return errno;
    FileHeader fh = {.magic = MAGIC, .id = id, .extents = n, .reserved = 0};
    static std::array<char, TABLE_BYTES> first;
    if (table > first.size()) {
        port::fd_close(fd);
        return EINVAL;
    }
    memcpy(first.data(), &fh, sizeof fh);
    memcpy(first.data() + sizeof fh, extents.data(), n * sizeof(Extent));
    bool ok =
        pwrite(fd, first.data(), table, 0) == static_cast<ptrdiff_t>(table);
    /* sparse: a page of a freed large block (beyond its free-list link)
       or of zeros is a hole, which the loader's private mapping reads as
       zeros.  Freed blocks are the old capacities of grown arrays: about
       40% of the heap of a big prefix */
    static std::array<uint8_t, IMAGE_HEAP_BYTES / PAGE / 8> skip;
    memset(skip.data(), 0,
           round_up(h->bump - IMAGE_ZONE_BASE, PAGE * 8) / PAGE / 8);
    for (unsigned k = SMALL_CLASSES; k < CLASSES; k++)
        for (auto *f = static_cast<FreeBlock *>(h->free_lists[k]); f;
             f = f->next) {
            uintptr_t from =
                round_up(address_of(f) + PAGE, PAGE) - IMAGE_ZONE_BASE;
            uintptr_t to = address_of(f) +
                           static_cast<size_t *>(static_cast<void *>(f))[-2] -
                           IMAGE_ZONE_BASE;
            for (uintptr_t a = from; a + PAGE <= to; a += PAGE)
                skip[a / PAGE / 8] |=
                    static_cast<uint8_t>(1u << (a / PAGE % 8));
        }
    for (unsigned i = 0; ok && i < n; i++) {
        const char *src = pointer_at<const char>(extents[i].address);
        for (size_t done = 0; ok && done < extents[i].length;) {
            size_t run = 0;
            while (done + run < extents[i].length &&
                   !page_is_hole(src + done + run,
                                 extents[i].address + done + run, skip.data()))
                run += PAGE;
            for (size_t w = 0; ok && w < run;) {
                ptrdiff_t got =
                    pwrite(fd, src + done + w, run - w,
                           static_cast<off_t>(extents[i].offset + done + w));
                if (got <= 0)
                    ok = false;
                else
                    w += static_cast<size_t>(got);
            }
            done += run;
            if (done < extents[i].length)
                done += PAGE; /* the hole */
        }
    }
    if (ok && port::fd_truncate(fd, static_cast<off_t>(at)))
        ok = false;
    int e = errno;
    if (port::fd_close(fd))
        ok = false;
    if (!ok || rename(temporary.data(), path)) {
        port::path_remove(temporary.data());
        if (!e)
            e = EIO;
        return e;
    }
    return 0;
}

/* the files mapped before `upto` in the list (a load that failed) */
static void unmap_files(ZoneHeader *h, const void *upto)
{
    for (auto *f = static_cast<MappedFile *>(h->roots[IMAGE_ROOT_FILES]);
         f && f != upto; f = f->next)
        munmap(pointer_at(f->address), round_up(f->size + 16, PAGE));
}

int image_load(const char *path, uint64_t id)
{
    snapshot_executable();
    int fd = port::fd_open(path, port::OPEN_READ | port::OPEN_CLOEXEC);
    if (fd < 0)
        return errno;
    port::FileStat st;
    static std::array<char, TABLE_BYTES> first;
    int result = EINVAL;
    unsigned mapped = 0;
    std::array<Extent, MAX_EXTENTS> extents;

    if (port::fd_stat(fd, &st) || st.st_size < static_cast<off_t>(PAGE) ||
        port::fd_pread(fd, first.data(), first.size(), 0) <
            static_cast<ptrdiff_t>(PAGE))
        goto fail;
    FileHeader fh;
    memcpy(&fh, first.data(), sizeof fh);
    if (fh.magic != MAGIC || fh.id != id || fh.extents == 0 ||
        fh.extents > MAX_EXTENTS ||
        sizeof fh + fh.extents * sizeof(Extent) > TABLE_BYTES)
        goto fail;
    memcpy(extents.data(), first.data() + sizeof fh,
           fh.extents * sizeof(Extent));
    if (extents[0].address != IMAGE_ZONE_BASE ||
        extents[0].length < sizeof(ZoneHeader))
        goto fail;
    for (unsigned i = 0; i < fh.extents; i++) {
        const Extent &x = extents[i];
        if (x.address % PAGE || x.length % PAGE || x.offset % PAGE ||
            x.address < IMAGE_ZONE_BASE ||
            x.address + x.length > IMAGE_ZONE_BASE + IMAGE_ZONE_BYTES ||
            x.offset + x.length > static_cast<uint64_t>(st.st_size))
            goto fail;
    }
    for (; mapped < fh.extents; mapped++) {
        const Extent &x = extents[mapped];
        if (!x.length)
            continue;
        void *got =
            mmap(pointer_at(x.address), x.length, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd,
                 static_cast<off_t>(x.offset));
        if (got == MAP_FAILED || got != pointer_at(x.address)) {
            if (got != MAP_FAILED)
                munmap(got, x.length);
            result = EEXIST;
            goto fail;
        }
    }
    {
        ZoneHeader *h = header();
        if (h->magic != MAGIC || h->id != id)
            goto fail;
        /* root 0 is the continuation: a zeroed one is a damaged image */
        if (address_of(h->roots[0]) < IMAGE_ZONE_BASE ||
            address_of(h->roots[0]) >= IMAGE_ZONE_BASE + IMAGE_ZONE_BYTES)
            goto fail;
        /* the source files the image reads, from the files themselves */
        for (auto *f = static_cast<MappedFile *>(h->roots[IMAGE_ROOT_FILES]); f;
             f = f->next) {
            int file =
                port::fd_open(f->path, port::OPEN_READ | port::OPEN_CLOEXEC);
            port::FileStat fs;
            bool same = file >= 0 && !port::fd_stat(file, &fs) &&
                        static_cast<uint64_t>(fs.st_size) == f->size &&
                        fs.st_mtim.tv_sec == f->mtime_seconds &&
                        fs.st_mtim.tv_nsec == f->mtime_nanoseconds;
            if (!same || !map_file_at(file, f->address, f->size)) {
                if (file >= 0)
                    port::fd_close(file);
                unmap_files(h, f);
                goto fail;
            }
            port::fd_close(file);
        }
        /* the heap and the slots grow in anonymous memory past the file's */
        size_t file_end = round_up(h->bump - IMAGE_ZONE_BASE, PAGE);
        h->mapped_end = IMAGE_ZONE_BASE + file_end;
        /* each slot's whole range is ours again; the file mapped its front */
        for (uint32_t i = 0; i < h->slots_used; i++) {
            uintptr_t at = slots_start() + size_t{i} * IMAGE_SLOT_BYTES;
            uintptr_t used_end = at;
            for (unsigned k = 1; k < fh.extents; k++)
                if (extents[k].address == at)
                    used_end = at + extents[k].length;
            if (used_end < at + IMAGE_SLOT_BYTES &&
                !map_range(used_end, at + IMAGE_SLOT_BYTES - used_end))
                goto fail;
        }
        /* the same for each job region */
        for (uint32_t i = 0; i < h->region_count; i++) {
            uintptr_t at = h->regions[i].address;
            uintptr_t used_end = at;
            for (unsigned k = 1; k < fh.extents; k++)
                if (extents[k].address == at)
                    used_end = at + extents[k].length;
            if (used_end < at + h->regions[i].size &&
                !map_range(used_end, at + h->regions[i].size - used_end))
                goto fail;
        }
    }
    port::fd_close(fd);
    image_zone_on = true;
    vaddress_reserve_override = image_region_reserve;
    image_zone_loaded = true;
    return 0;
fail:
    for (unsigned i = 0; i < mapped; i++)
        if (extents[i].length)
            munmap(pointer_at(extents[i].address), extents[i].length);
    port::fd_close(fd);
    return result;
}

void *image_realloc_any(void *p, size_t n)
{
    if (image_zone_contains(p))
        return image_realloc(p, n);
    if (!p)
        return image_alloc(n);
    void *q = image_alloc(n);
    if (q) {
        size_t have = malloc_usable_size(p);
        if (have > n)
            have = n;
        memcpy(q, p, have);
        ::free(p);
    }
    return q;
}

} // namespace port

#else /* no image on other hosts: the zone is never made */

#include <errno.h>
#include <stdlib.h>

namespace port
{

bool image_zone_on = false;
bool image_zone_loaded = false;
uint64_t image_id_salt = 0;

bool image_zone_create()
{
    return false;
}
void *image_alloc(size_t n)
{
    return malloc(n);
}
void *image_calloc(size_t n, size_t size)
{
    return calloc(n, size);
}
void *image_realloc(void *p, size_t n)
{
    return realloc(p, n);
}
void *image_realloc_any(void *p, size_t n)
{
    return realloc(p, n);
}
void image_free(void *p)
{
    free(p);
}
size_t image_usable_size(void *)
{
    return 0;
}
void *image_slot_next()
{
    return nullptr;
}
void *image_region_reserve(size_t)
{
    return nullptr;
}
void image_root_set(unsigned, void *)
{
}
void *image_root_get(unsigned)
{
    return nullptr;
}
int image_write(const char *, uint64_t)
{
    return ENOSYS;
}
int image_load(const char *, uint64_t)
{
    return ENOSYS;
}
void image_capture_executable()
{
}
void image_restore_executable()
{
}
const char *image_map_file(const char *, size_t *)
{
    return nullptr;
}
uint64_t image_binary_id()
{
    return 0;
}
void image_set_output(const char *)
{
}
const char *image_output()
{
    return nullptr;
}

} // namespace port
#endif
