/* reserve.cpp: address space mapped where it is touched (include/port/reserve.h) */
#include "common/bytes.h"
#include "port/memory.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <atomic>
#include <array>
#include <bit>
#include "common/attributes.h"
#include "common/startup.h"
#include "port/reserve.h"

#include <errno.h>
#include <fcntl.h>
#include "port/sync.h"
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "common/asan.h"
#include "common/fail.h"

#if defined(__GLIBC__)
#include <malloc.h>
#include <sys/mman.h>

/* glibc raises its mmap threshold as blocks are freed, up to 32 MB, so a
   growing table below that is moved by realloc within the heap and the
   blocks it leaves stay resident.  A fixed threshold keeps every large
   block in a mapping of its own: realloc grows it with mremap, free
   unmaps it (peak RSS of 40 LLVM TUs -2.8%, CPU unchanged) */
namespace port
{
static void vaddress_malloc_threshold();
static common::AtStartup vaddress_malloc_threshold_startup{
    vaddress_malloc_threshold};

static void vaddress_malloc_threshold()
{
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
    /* HACK: the heap is one range from the start, in huge pages past its first MiBs */
    const char *const knob = getenv("HACK_HEAP"); /* MiB of small pages first, -1: off */
    const long first = knob ? atol(knob) : 8;
    if (first < 0) return;
    constexpr size_t whole = size_t{2} << 30, huge = size_t{2} << 20;
    mallopt(M_TOP_PAD, static_cast<int>(whole - 1));
    void *p = malloc(64);
    const auto at = (reinterpret_cast<uintptr_t>(p) + (static_cast<size_t>(first) << 20) + huge - 1) & ~(huge - 1);
    free(p);
    madvise(reinterpret_cast<void *>(at), whole - (size_t{16} << 20) - (static_cast<size_t>(first) << 20), MADV_HUGEPAGE);
}
} // namespace port
#endif

namespace port
{
void heap_freed_pages_drop()
{
#if defined(__GLIBC__)
    malloc_trim(0);
#endif
}
} // namespace port

#if defined(__SANITIZE_THREAD__)
#define VRESERVE_SANITIZED true
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer) ||     \
    __has_feature(memory_sanitizer)
#define VRESERVE_SANITIZED true
#endif
#endif
#if !defined(VRESERVE_SANITIZED) && (VCC_ASAN || defined(__SANITIZE_ADDRESS__))
#define VRESERVE_SANITIZED true
#endif

#if defined(__linux__)
#include <sys/resource.h>
#include <sys/mman.h> /* the lazy zone below maps and faults pages itself */
#endif
#if defined(__linux__) && defined(MAP_FIXED_NOREPLACE) &&                      \
    !defined(VRESERVE_SANITIZED)
#define VRESERVE_LAZY true
#endif

namespace port
{

/* Huge pages past the start of a large reservation: one fault for 2 MiB, not
   512 (a 7 MB C file: 4.9 s of CPU without, 4.0 s with).  Not in the first
   8 MiB, which is all that most of them use of it */
extern void *(*hack_reserve)(size_t);
void *(*hack_reserve)(size_t);
static void *vaddress_map_whole(size_t n)
{
    if (hack_reserve)
        return hack_reserve(n);
    void *p = port::memory_map_lazy(n);
#if defined(__linux__)
    constexpr size_t small = size_t{8} << 20;
    if (p && n >= 8 * small)
        madvise(static_cast<char *>(p) + small, n - small, MADV_HUGEPAGE);
#endif
    return p;
}

#ifndef VRESERVE_LAZY

void *vaddress_reserve(size_t n)
{
    return vaddress_map_whole(n);
}

void vaddress_touch(const void *p, size_t n)
{
    port::memory_touch(p, n);
}

void vaddress_drop(void *p, size_t n)
{
    if (!port::memory_reset(p, n))
        common::job_fail_errno("cannot map fresh pages for a job region");
}

#else

/* a range of the zone: [base, base + size) is ours, [base, base + limit)
   the reservation (the rest a guard gap); base's page is mapped while the
   range is in use */
struct VaddressRange {
    uintptr_t base;
    size_t size;
    size_t limit;
    uintptr_t frontier; /* the end of the chunks mapped front to back */
    uint32_t faults;    /* chunks mapped at the frontier */
    size_t scattered;   /* bytes mapped for touches away from it */
};

enum {
    VaddressRanges = 1 << 14,
    VaddressGuard = 1 << 16,
    VaddressFirstChunkShift = 16, /* 64 KiB */
    VaddressChunkDoublings = 10,  /* up to 64 MiB */
    VaddressScattered = 1 << 12,  /* a touch away from the frontier: a page */
    VaddressScatteredPerDoubling = 64,
    VaddressScatteredDoublings = 9, /* up to 2 MiB */
};

static std::array<VaddressRange, port::VaddressRanges> vaddress_ranges;
static uint32_t vaddress_range_count;
static uintptr_t vaddress_zone_low, vaddress_zone_high, vaddress_zone_next;
static size_t vaddress_page;
static int vaddress_lazy;
static struct sigaction vaddress_previous;
static port::Once vaddress_once = PORT_ONCE_INIT;
static port::Once vaddress_zone_once = PORT_ONCE_INIT;
static port::Mutex vaddress_lock = PORT_MUTEX_INIT;

/* maps [p, p + n) where nothing is mapped; 0, or the errno */
static int vaddress_map_fixed(uintptr_t p, size_t n)
{
    void *got = mmap(
        reinterpret_cast<void *>(p), n, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);

    if (got == MAP_FAILED)
        return errno;
    if (reinterpret_cast<uintptr_t>(got) !=
        p) { /* a kernel before 4.17 took it as a hint */
        port::memory_unmap(got, n);
        return EEXIST;
    }
    /* a big chunk in huge pages: one fault for 2 MiB, not 512 */
    if (n >= (4u << 20))
        madvise(got, n, MADV_HUGEPAGE);
    return 0;
}

static VaddressRange *vaddress_range_of(uintptr_t a)
{
    uint32_t lo = 0, hi = std::atomic_ref(vaddress_range_count)
                              .load(std::memory_order_acquire);

    /* the ranges were made at rising addresses */
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (vaddress_ranges[mid].base <= a)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (!lo)
        return nullptr;
    VaddressRange *r = &vaddress_ranges[lo - 1];
    if (a - r->base >=
        std::atomic_ref(r->limit).load(std::memory_order_acquire))
        return nullptr;
    return r;
}

/* the touched address a of r: the chunk around it mapped, as little as
   will do and exponentially more as a range keeps growing.  A touch just
   past the frontier (an arena or array filled front to back) maps the next
   chunk there, 64 KiB doubling to 64 MiB; any other (a hash table) maps a
   page around it, the unit doubling every 64 such touches, to 2 MiB */
static void vaddress_grow(VaddressRange *r, uintptr_t a)
{
    uintptr_t frontier =
        std::atomic_ref(r->frontier).load(std::memory_order_relaxed);
    uintptr_t end_of_range = r->base + r->limit;
    /* scattered touches map a page; the unit doubles every
       VADDRESS_SCATTERED_PER_DOUBLING of them in the range, to 2 MiB:
       a table a job barely touches costs pages, one it fills takes
       exponentially fewer faults */
    size_t density =
        std::atomic_ref(r->scattered).fetch_add(1, std::memory_order_relaxed) /
        port::VaddressScatteredPerDoubling;
    uint32_t scattered = 0;
    while (density && scattered < port::VaddressScatteredDoublings) {
        density >>= 1;
        scattered++;
    }
    size_t chunk = static_cast<size_t>(port::VaddressScattered) << scattered;
    chunk =
        std::max(chunk, vaddress_page); /* (16 or 64 KiB pages on some arm64) */

    uintptr_t start = a & ~static_cast<uintptr_t>(chunk - 1);
    uint32_t k = std::atomic_ref(r->faults).load(std::memory_order_relaxed);
    k = std::min<uint32_t>(k, port::VaddressChunkDoublings);
    size_t next = static_cast<size_t>(1) << (port::VaddressFirstChunkShift + k);
    /* within 64 KiB of it: an array written in order touches the page at
       the frontier, a hash table's slot lands there rarely */
    if (a >= frontier && a - frontier < (static_cast<size_t>(1)
                                         << port::VaddressFirstChunkShift)) {
        chunk = next;
        start = frontier;
        std::atomic_ref(r->faults).fetch_add(1, std::memory_order_relaxed);
    }
    common::keep_max(start, r->base);

    for (;;) {
        uintptr_t end = start + chunk;
        common::keep_min(end, end_of_range);
        int e = vaddress_map_fixed(start, end - start);
        if (!e) {
            /* a chunk over the frontier moves it (a race only leaves it
               lower: the next touch there maps from it again) */
            if (start <= frontier && frontier < end)
                std::atomic_ref(r->frontier)
                    .compare_exchange_strong(frontier, end,
                                             std::memory_order_relaxed,
                                             std::memory_order_relaxed);
            return;
        }
        if (chunk > vaddress_page) {
            /* part of it is mapped, or the limit is near: the half the
               touch is in */
            chunk /= 2;
            start = start + ((a - start) & ~static_cast<uintptr_t>(chunk - 1));
            continue;
        }
        if (e == EEXIST) /* another thread mapped this page first */
            return;
        common::job_fail("out of address space (ulimit -v)");
    }
}

static void vaddress_fault(int sig, siginfo_t *info, void *context)
{
    auto a = std::bit_cast<uintptr_t>(info->si_addr);

    if (info->si_code == SEGV_MAPERR && a >= vaddress_zone_low &&
        a < vaddress_zone_high) {
        VaddressRange *r = vaddress_range_of(a);
        if (r) {
            /* the interrupted code may be between a system call and its
               errno */
            int saved = errno;
            vaddress_grow(r, a);
            errno = saved;
            return;
        }
    }
    /* not ours: as if this handler were not there */
    if (vaddress_previous.sa_flags & SA_SIGINFO) {
        vaddress_previous.sa_sigaction(sig, info, context);
        return;
    }
    if (vaddress_previous.sa_handler != SIG_DFL &&
        vaddress_previous.sa_handler != SIG_IGN) {
        vaddress_previous.sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL); /* the access faults again, and the default ends it */
}

/* The main stack grows a page at a time, and each page counts against
   ulimit -v: once reservations have used the space up, a deeper call (the
   error report itself, a first call through the PLT) would be an unreportable
   SIGSEGV.  Touch what a job needs while there is still room. */
constexpr size_t stack_prefault = 128 * 1024;
VNOINLINE static void vaddress_stack_touch()
{
    std::array<volatile char, stack_prefault> probe;
    for (size_t i = probe.size(); i; i -= vaddress_page)
        probe[i - 1] = 0;
}

/* (the kernel answers a stack that may not grow with a SIGSEGV: ask first
   whether as much and a frame can be mapped) */
static bool vaddress_stack_prefault()
{
    void *room = mmap(nullptr, 2 * stack_prefault, PROT_NONE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (room == MAP_FAILED)
        return false;
    munmap(room, 2 * stack_prefault);
    vaddress_stack_touch();
    return true;
}

/* whether an untouched mapping costs something here: a limit on the address
   space, or a kernel that counts every mapping as memory (overcommit_memory
   2, which ignores NORESERVE).  A smaller address space alone (39 bits,
   Valgrind) is not one: what is reserved usually fits, and the first
   reservation that does not turns to the zone (vaddress_reserve) */
static bool vaddress_is_limited()
{
    struct rlimit limit = {};
    if (getrlimit(RLIMIT_AS, &limit) || limit.rlim_cur != RLIM_INFINITY)
        return true;
    int f = open("/proc/sys/vm/overcommit_memory", O_RDONLY | O_CLOEXEC);
    char mode = 0;
    if (f < 0)
        return false;
    ssize_t n = read(f, &mode, 1);
    close(f);
    return n == 1 && mode == '2';
}

/* the job regions' debug modes ask mincore about whole regions, which fails
   on a range with holes (port/job-regions.cpp) */
static bool vaddress_is_debugged()
{
    return getenv("VCC_VMREG_CHECK") || getenv("VCC_VMREG_STATS");
}

/* the zone could not begin.  A job_fail there would leave port::once under way
   for good, and the next job's reservation waiting for it: vaddress_reserve
   ends the job, after the once and only for what does not fit either */
static int vaddress_is_full;

static void vaddress_full_check()
{
    if (std::atomic_ref(vaddress_is_full).load(std::memory_order_relaxed))
        common::job_fail("out of address space (ulimit -v)");
}

/* the zone and its handler: installed only where they are needed */
static void vaddress_zone_begin()
{
    if (vaddress_is_debugged())
        return;
    vaddress_page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    if (!vaddress_stack_prefault()) {
        std::atomic_ref(vaddress_is_full).store(1, std::memory_order_relaxed);
        return;
    }

    /* the top of user address space: the stack is just below it */
    int local = 0;
    auto s = reinterpret_cast<uintptr_t>(&local);
    uintptr_t top = static_cast<uintptr_t>(1) << std::bit_width(s);
    vaddress_zone_low = top / 32;
    vaddress_zone_high = top / 32 * 12;
    auto program = reinterpret_cast<uintptr_t>(&vaddress_zone_begin);
    if (program >= vaddress_zone_low && program < vaddress_zone_high)
        vaddress_zone_high =
            program & ~static_cast<uintptr_t>(port::VaddressGuard - 1);
    if (vaddress_zone_high <=
        vaddress_zone_low + (static_cast<uintptr_t>(1) << 32))
        return; /* (a host whose program sits low: keep the old way) */
    vaddress_zone_next = vaddress_zone_low;

    struct sigaction sa{};
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = vaddress_fault;
    /* NODEFER: an out-of-space fault longjmps out of the handler to the
       job's end (vjob_fail), and the next job's faults must still come */
    sa.sa_flags = SA_SIGINFO | SA_NODEFER | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGSEGV, &sa, &vaddress_previous))
        return;
    std::atomic_ref(vaddress_lazy).store(1, std::memory_order_release);
}

static bool vaddress_is_lazy()
{
    return std::atomic_ref(vaddress_lazy).load(std::memory_order_acquire) != 0;
}

/* Under Valgrind: no search for leaks when the program ends.  It reads every
   reserved page, tens of gigabytes of zeros, and takes minutes.  The request
   is Valgrind's (valgrind.h, VALGRIND_CLO_CHANGE): instructions that do
   nothing on a processor */
static void vaddress_leak_search_stop()
{
    static constexpr auto option = std::to_array("--leak-check=no");
    std::array<uint64_t, 6> request = {
        0x1203, std::bit_cast<uint64_t>(option.data()), 0, 0, 0, 0};
#if defined(__x86_64__)
    uint64_t answer = 0;
    __asm__ volatile("rolq $3, %%rdi; rolq $13, %%rdi\n\t"
                     "rolq $61, %%rdi; rolq $51, %%rdi\n\t"
                     "xchgq %%rbx, %%rbx"
                     : "=d"(answer)
                     : "a"(request.data()), "0"(answer)
                     : "cc", "memory");
#elif defined(__aarch64__)
    __asm__ volatile("mov x3, #0\n\tmov x4, %0\n\t"
                     "ror x12, x12, #3; ror x12, x12, #13\n\t"
                     "ror x12, x12, #51; ror x12, x12, #61\n\t"
                     "orr x10, x10, x10"
                     :
                     : "r"(request.data())
                     : "cc", "memory", "x3", "x4");
#else
    (void)request;
#endif
}

static void vaddress_init()
{
    vaddress_leak_search_stop();
    if (vaddress_is_limited())
        port::once(&vaddress_zone_once, vaddress_zone_begin);
}

/* a range that was given back (its first page unmapped) and is at least
   size long, or NULL.  Nothing says when one is given back, so the ranges
   are asked in turn, a few a call: a full table with every range in use
   (many threads' reservations) costs a call a constant, not a system call
   per range under the lock */
static VaddressRange *vaddress_take_back(size_t size)
{
    static uint32_t cursor;
    unsigned char resident = 0;
    unsigned asked = 0;

    for (uint32_t i = 0; i < vaddress_range_count && asked < 16; i++) {
        if (cursor >= vaddress_range_count)
            cursor = 0;
        VaddressRange *r = &vaddress_ranges[cursor++];
        if (r->size < size)
            continue;
        asked++;
        if (mincore(reinterpret_cast<void *>(r->base), vaddress_page,
                    &resident) == 0 ||
            errno != ENOMEM)
            continue; /* still mapped: in use */
        /* the rest of it too: a caller may have unmapped only the start */
        if (!port::memory_unmap(reinterpret_cast<void *>(r->base), r->size))
            continue;
        return r;
    }
    return nullptr;
}

/* a range of the zone for n bytes, its first page mapped, or NULL */
static void *vaddress_claim(size_t n)
{
    size_t size =
        common::align_up_power(n, port::VaddressGuard) + port::VaddressGuard;

    while (vaddress_zone_next + size <= vaddress_zone_high &&
           vaddress_range_count < port::VaddressRanges) {
        uintptr_t base = vaddress_zone_next;
        vaddress_zone_next += size;
        int e = vaddress_map_fixed(base, vaddress_page);
        if (e == ENOMEM || e == EAGAIN)
            return nullptr; /* ulimit -v: every later range fails too, and
                               trying the whole zone one range at a time
                               never ends */
        if (e)
            continue; /* something is there: past it */
        VaddressRange *r = &vaddress_ranges[vaddress_range_count];
        r->base = base;
        r->size = size;
        r->limit = common::align_up_power(n, vaddress_page);
        r->faults = 0;
        r->scattered = 0;
        r->frontier = base + vaddress_page;
        std::atomic_ref(vaddress_range_count)
            .store(vaddress_range_count + 1, std::memory_order_release);
        return reinterpret_cast<void *>(base);
    }
    VaddressRange *r = vaddress_take_back(size);
    if (!r || vaddress_map_fixed(r->base, vaddress_page))
        return nullptr;
    r->faults = 0;
    r->scattered = 0;
    r->frontier = r->base + vaddress_page;
    std::atomic_ref(r->limit).store(common::align_up_power(n, vaddress_page),
                                    std::memory_order_release);
    return reinterpret_cast<void *>(r->base);
}

void *vaddress_reserve(size_t n)
{
    port::once(&vaddress_once, vaddress_init);
    if (!vaddress_is_lazy() || !n) {
        void *whole = vaddress_map_whole(n);
        if (whole || !n)
            return whole;
        /* the address space is used up: from here only what is touched */
        port::once(&vaddress_zone_once, vaddress_zone_begin);
        vaddress_full_check();
        if (!vaddress_is_lazy())
            return nullptr;
    }
    port::mutex_lock(&vaddress_lock);
    void *p = vaddress_claim(n);
    port::mutex_unlock(&vaddress_lock);
    if (!p)
        return vaddress_map_whole(n);
    return p;
}

void vaddress_touch(const void *p, size_t n)
{
    auto a = reinterpret_cast<uintptr_t>(p);

    if (!vaddress_is_lazy() || !n || a < vaddress_zone_low ||
        a >= vaddress_zone_high)
        return;
    /* a read of each page: an untouched one faults, and is mapped */
    uintptr_t end = a + n;
    for (a &= ~static_cast<uintptr_t>(vaddress_page - 1); a < end;
         a += vaddress_page)
        (void)*reinterpret_cast<const volatile char *>(a);
}

void vaddress_drop(void *p, size_t n)
{
    auto a = reinterpret_cast<uintptr_t>(p);

    if (!vaddress_is_lazy() || !vaddress_range_of(a)) {
        if (mmap(p, n, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1,
                 0) == MAP_FAILED)
            common::job_fail_errno("cannot map fresh pages for a job region");
        return;
    }
    VaddressRange *r = vaddress_range_of(a);
    if (a == r->base) { /* the first page marks the range in use */
        memset(p, 0, vaddress_page);
        a += vaddress_page;
        n -= vaddress_page;
    }
    port::memory_unmap(reinterpret_cast<void *>(a),
                       n); /* touched again, it is mapped zero again */
    /* from here a job fills it front to back again */
    if (a < std::atomic_ref(r->frontier).load(std::memory_order_relaxed)) {
        std::atomic_ref(r->frontier).store(a, std::memory_order_relaxed);
        std::atomic_ref(r->faults).store(0, std::memory_order_relaxed);
    }
}

#endif

} // namespace port
