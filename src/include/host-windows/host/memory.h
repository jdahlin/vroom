#ifndef VCC_HOST_MEMORY_H
#define VCC_HOST_MEMORY_H
/*
 * Anonymous memory from the host, Windows: port/memory.h is the interface,
 * this is one of its two implementations (include/host-posix/host/memory.h is
 * the other).  Windows charges commit up front, so a large reservation counts
 * against the commit limit (H3: reserve in address space and commit as the
 * regions grow).  Huge pages are not hinted.
 */
#include "common/region.h"
#include <algorithm>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <windows.h>
#include <psapi.h> /* PSAPI_WORKING_SET_EX_INFORMATION */

namespace port
{
inline void memory_touch(const void *p, size_t n);

namespace detail
{
/* Big mappings are reserved address space whose pages are committed when
   touched (a vectored exception handler), as Linux's overcommit and
   port/reserve.h's zone do: a 16 GiB table would otherwise count against the
   commit limit.  The table lists them (base 0: a free slot). */
inline constexpr size_t LAZY_MINIMUM = size_t(1) << 20;
inline constexpr size_t LAZY_CHUNK = size_t(1) << 20;
/* One per live reservation: the C++ front end keeps one per stable array, a hundred or more per translation unit
   in flight, so this is a few thousand times the threads. */
inline constexpr int LAZY_SLOTS = 16384;
struct LazyRange {
    std::atomic<uintptr_t> base;
    std::atomic<size_t> size;
};
/* with VCC_LAZY_REPORT: the stack of each reservation, per slot (a leak finder) */
inline void *(*lazy_callers)[6] = nullptr;
inline LazyRange lazy_ranges[LAZY_SLOTS];
inline std::atomic<int>
    lazy_used; /* slots at or below this index have been taken at some time */

inline LazyRange *lazy_range_of(uintptr_t address)
{
    int used = lazy_used.load(std::memory_order_acquire);

    for (int i = 0; i < used; i++) {
        LazyRange &r = lazy_ranges[i];
        uintptr_t base = r.base.load(std::memory_order_acquire);

        if (base && address >= base &&
            address - base < r.size.load(std::memory_order_relaxed))
            return &r;
    }
    return nullptr;
}

inline LONG CALLBACK lazy_fault(EXCEPTION_POINTERS *info)
{
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION ||
        info->ExceptionRecord->NumberParameters < 2)
        return EXCEPTION_CONTINUE_SEARCH;
    auto address =
        static_cast<uintptr_t>(info->ExceptionRecord->ExceptionInformation[1]);
    LazyRange *r = lazy_range_of(address);

    if (!r)
        return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t base = r->base.load(std::memory_order_relaxed);
    size_t size = r->size.load(std::memory_order_relaxed);
    uintptr_t from = base + ((address - base) & ~(LAZY_CHUNK - 1));
    size_t length =
        std::min(LAZY_CHUNK, static_cast<size_t>(base + size - from));

    if (!VirtualAlloc(reinterpret_cast<void *>(from), length, MEM_COMMIT,
                      PAGE_READWRITE))
        return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* dbghelp's SYMBOL_INFO (the header is not included here) */
struct SymbolInfo {
    ULONG SizeOfStruct, TypeIndex;
    ULONG64 Reserved[2];
    ULONG Index, Size;
    ULONG64 ModBase;
    ULONG Flags;
    ULONG64 Value, Address;
    ULONG Register, Scope, Tag, NameLen, MaxNameLen;
    CHAR Name[256];
};

/* VCC_LAZY_REPORT=1: at exit, the reservations still live, grouped by the stack that made them (address space has no leak finder here) */
inline void lazy_report()
{
    using SymInit = BOOL(WINAPI *)(HANDLE, PCSTR, BOOL);
    using SymFrom = BOOL(WINAPI *)(HANDLE, DWORD64, PDWORD64, SymbolInfo *);
    HMODULE dbg = LoadLibraryA("dbghelp.dll");
    HANDLE me = GetCurrentProcess();
    int used = lazy_used.load(std::memory_order_acquire);
    int live = 0;

    auto init = reinterpret_cast<SymInit>(
        reinterpret_cast<void *>(GetProcAddress(dbg, "SymInitialize")));
    auto from = reinterpret_cast<SymFrom>(
        reinterpret_cast<void *>(GetProcAddress(dbg, "SymFromAddr")));
    if (init)
        init(me, nullptr, TRUE);
    for (int i = 0; i < used; i++)
        live += lazy_ranges[i].base.load() != 0;
    fprintf(stderr, "lazy ranges: %d live, %d slots used\n", live, used);
    for (int i = 0, shown = 0; i < used && shown < 400; i++) {
        size_t n = lazy_ranges[i].size.load();
        int same = 0;

        if (!lazy_ranges[i].base.load() || !n)
            continue;
        for (int k = i; k < used; k++)
            if (lazy_ranges[k].base.load() &&
                lazy_callers[k][2] == lazy_callers[i][2] &&
                lazy_ranges[k].size.load() == n) {
                same++;
                if (k != i)
                    lazy_ranges[k].size.store(0); /* counted */
            }
        fprintf(stderr, "  %d x %zu bytes:", same, n);
        for (int f = 1; f < 5; f++) {
            SymbolInfo sym = {};
            DWORD64 off = 0;

            sym.SizeOfStruct = 88; /* sizeof(SYMBOL_INFO) without the name */
            sym.MaxNameLen = 255;
            if (from && from(me, reinterpret_cast<DWORD64>(lazy_callers[i][f]),
                             &off, &sym))
                fprintf(stderr, " < %s", sym.Name);
            else
                fprintf(stderr, " < rva %llx",
                        static_cast<unsigned long long>(
                            reinterpret_cast<uintptr_t>(lazy_callers[i][f]) -
                            reinterpret_cast<uintptr_t>(
                                GetModuleHandleA(nullptr))));
        }
        fprintf(stderr, "\n");
        shown++;
    }
}

inline void lazy_install()
{
    static const PVOID handler = AddVectoredExceptionHandler(1, lazy_fault);

    (void)handler;
    common::region_commit = memory_touch;
    if (!lazy_callers && getenv("VCC_LAZY_REPORT")) {
        lazy_callers = static_cast<void *(*)[6]>(
            VirtualAlloc(nullptr, sizeof(void *[6]) * LAZY_SLOTS,
                         MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (lazy_callers)
            atexit(lazy_report);
    }
}

inline void *lazy_reserve(void *at, size_t n)
{
    void *p = VirtualAlloc(at, n, MEM_RESERVE, PAGE_READWRITE);

    if (!p)
        return nullptr;
    lazy_install();
    for (int i = 0; i < LAZY_SLOTS; i++) {
        LazyRange &r = lazy_ranges[i];
        uintptr_t none = 0;

        if (r.base.compare_exchange_strong(none, ~uintptr_t(0))) {
            int high = lazy_used.load(std::memory_order_relaxed);

            while (high < i + 1 && !lazy_used.compare_exchange_weak(
                                       high, i + 1, std::memory_order_release))
                ;
            r.size.store(n, std::memory_order_relaxed);
            if (lazy_callers)
                CaptureStackBackTrace(1, 6, lazy_callers[i], nullptr);
            r.base.store(reinterpret_cast<uintptr_t>(p),
                         std::memory_order_release);
            /* the first chunk now: a first write faulting inside a
               string instruction was lost under the VM's emulation */
            VirtualAlloc(p, std::min(LAZY_CHUNK, n), MEM_COMMIT,
                         PAGE_READWRITE);
            return p;
        }
    }
    /* no slot: commit it all */
    if (!VirtualAlloc(p, n, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree(p, 0, MEM_RELEASE);
        return nullptr;
    }
    return p;
}
} // namespace detail

inline void *memory_map(size_t n)
{
    return VirtualAlloc(nullptr, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

/* address space committed when touched (port/reserve.h): a system call
   reading or writing it goes through memory_touch first */
inline void *memory_map_lazy(size_t n)
{
    if (n >= detail::LAZY_MINIMUM)
        return detail::lazy_reserve(nullptr, n);
    return memory_map(n);
}

inline void *memory_map_at(void *at, size_t n)
{
    return VirtualAlloc(at, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

/* [p, p + n) committed, for a system call: the kernel does not fault pages in for a buffer it reads or writes */
inline void memory_touch(const void *p, size_t n)
{
    auto address = reinterpret_cast<uintptr_t>(p);
    detail::LazyRange *r = detail::lazy_range_of(address);

    if (!r || !n)
        return;
    uintptr_t base = r->base.load(std::memory_order_relaxed);
    uintptr_t end = base + r->size.load(std::memory_order_relaxed);
    uintptr_t from = base + ((address - base) & ~(detail::LAZY_CHUNK - 1));

    for (uintptr_t a = from; a < address + n && a < end;
         a += detail::LAZY_CHUNK)
        VirtualAlloc(reinterpret_cast<void *>(a),
                     std::min(detail::LAZY_CHUNK, static_cast<size_t>(end - a)),
                     MEM_COMMIT, PAGE_READWRITE);
}

inline size_t page_size()
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwPageSize;
}

/* VirtualFree releases a whole reservation: n is not used */
inline bool memory_unmap(const void *p, size_t n)
{
    (void)n;
    if (auto *r = detail::lazy_range_of(reinterpret_cast<uintptr_t>(p)))
        r->base.store(0, std::memory_order_release);
    return VirtualFree(const_cast<void *>(p), 0, MEM_RELEASE) != 0;
}

inline bool memory_reset(void *p, size_t n)
{
    if (detail::lazy_range_of(reinterpret_cast<uintptr_t>(p)))
        return VirtualFree(p, n, MEM_DECOMMIT) !=
               0; /* committed again, zeroed, when touched */
    return VirtualFree(p, n, MEM_DECOMMIT) != 0 &&
           VirtualAlloc(p, n, MEM_COMMIT, PAGE_READWRITE) != nullptr;
}

/* (the heap's pages are not given up here) */
inline bool memory_forget(void *p, size_t n)
{
    (void)p;
    (void)n;
    return false;
}

inline bool memory_accessible(void *p, size_t n, bool accessible)
{
    (void)p;
    (void)n;
    (void)accessible;
    return false;
}

inline void memory_advise_huge(void *p, size_t n)
{
    (void)p;
    (void)n;
}

/* vec[k] & 1: page k of the n bytes at p is in the working set (resident);
   K32QueryWorkingSetEx is looked up, so that no import library is needed */
inline void memory_residency(void *p, size_t n, unsigned char *vec)
{
    using QueryFunction = BOOL(WINAPI *)(HANDLE, PVOID, DWORD);
    const size_t page = page_size();
    const size_t pages = n / page;
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    auto query = reinterpret_cast<QueryFunction>(reinterpret_cast<void *>(
        GetProcAddress(kernel, "K32QueryWorkingSetEx")));

    for (size_t k = 0; k < pages; k++)
        vec[k] = 0;
    if (!query)
        return;
    for (size_t first = 0; first < pages; first += 1024) {
        PSAPI_WORKING_SET_EX_INFORMATION info[1024];
        size_t count = pages - first;

        if (count > 1024)
            count = 1024;
        for (size_t k = 0; k < count; k++) {
            info[k].VirtualAddress =
                static_cast<char *>(p) + (first + k) * page;
            info[k].VirtualAttributes.Flags = 0;
        }
        if (!query(GetCurrentProcess(), info,
                   static_cast<DWORD>(count * sizeof info[0])))
            return;
        for (size_t k = 0; k < count; k++)
            if (info[k].VirtualAttributes.Valid)
                vec[first + k] = 1;
    }
}

/* up to n bytes of this process's memory at `from`, copied to `to`: the count read, 0 if unmapped (no fault) */
inline size_t memory_read_own(const void *from, void *to, size_t n)
{
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), from, to, n, &got))
        return 0;
    return static_cast<size_t>(got);
}

} // namespace port
#endif
