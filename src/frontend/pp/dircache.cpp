/*
 * Directory cache for #include resolution: which directories exist.
 *
 * An #include <linux/foo.h> is tried in every search directory until one
 * has it, and each miss is an open() that fails (~3 us, and serialised
 * system-wide on macOS: 8 threads miss no faster than 1).  Measured over
 * the kernel TUs, 94% of the distinct misses are in directories that do
 * not exist at all (arch/arm64/include/linux/, .../generated/linux/, ...:
 * kbuild's -I list is the same for every subtree), so the cache only
 * remembers, per directory, whether it exists: one probe per distinct
 * directory, shared by all threads, instead of one failed open() per
 * (directory, name).
 *
 * Listing directories (getattrlistbulk) to answer the remaining misses was
 * tried and measured slower: the few misses in existing directories are
 * cheaper than listing them.
 */
#include <atomic>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "port/memory.h"
#include "port/fd.h"
#include "frontend/pp/dircache.h"
#include "common/fail.h"
#include "port/reserve.h"
#include "common/intern.h"
#include "frontend/lex/lex.h"

namespace pp
{

enum {
    PpDirectoryUnknown,
    PpDirectoryProbing,
    PpDirectoryExists,
    PpDirectoryMissing
};

struct DirectoryNode {
    pp::DirectoryNode
        *next; /* the bucket's chain (see lex.c's lex_cache_entry_get) */
    uint32_t hash, path_length;
    std::atomic<int> state;
    std::atomic<uint32_t>
        epoch; /* the cache epoch (lex.h) a PP_DIRECTORY_MISSING answer was last checked in */
};

static inline char *directory_path(pp::DirectoryNode *p)
{
    return reinterpret_cast<char *>(p + 1);
}

constexpr auto PP_DIRECTORY_CACHE_TABLE_BITS = 14;
static std::atomic<pp::DirectoryNode *>
    directory_cache_table[1u << PP_DIRECTORY_CACHE_TABLE_BITS];

static char *directory_cache_base;
static std::atomic<size_t> directory_cache_used;
constexpr auto PP_DIRECTORY_CACHE_SIZE = 64ull << 20;

std::atomic<unsigned long> directory_probe_count; /* VPP_TIME */

void directory_cache_flush() /* (lex.c's lex_cache_flush) */
{
    for (auto &i : pp::directory_cache_table)
        std::atomic_store_explicit(&i, nullptr, std::memory_order_release);
}

static void *directory_cache_allocate(size_t n)
{
    char *b0 = std::atomic_ref(pp::directory_cache_base)
                   .load(std::memory_order_acquire);
    size_t off;

    if (!b0) {
        char *b = static_cast<char *>(
                 port::vaddress_reserve(PP_DIRECTORY_CACHE_SIZE)),
             *z = nullptr;

        if (!b)
            common::job_fail_errno("cannot reserve the directory cache");
        if (std::atomic_ref(pp::directory_cache_base)
                .compare_exchange_strong(z, b, std::memory_order_acq_rel,
                                         std::memory_order_acquire))
            b0 = b;
        else
            port::memory_unmap(b, PP_DIRECTORY_CACHE_SIZE),
                b0 = z; /* the winner's; never re-read base plainly (TSan) */
    }
    off = std::atomic_fetch_add(&pp::directory_cache_used,
                                (n + 15) & ~static_cast<size_t>(15));
    if (off + n > PP_DIRECTORY_CACHE_SIZE)
        common::job_fail_table_full("include directory cache full");
    return b0 + off;
}

static pp::DirectoryNode *directory_cache_node_get(const char *path,
                                                   size_t plen)
{
    uint32_t h = common::intern_hash(path, plen);
    std::atomic<pp::DirectoryNode *> *b =
        &pp::directory_cache_table[h >> (32 - PP_DIRECTORY_CACHE_TABLE_BITS)];
    pp::DirectoryNode *head = std::atomic_load_explicit(
                          b, std::memory_order_acquire),
                      *seen = nullptr, *mine = nullptr;

    for (;;) {
        for (pp::DirectoryNode *e = head; e != seen; e = e->next)
            if (e->hash == h && e->path_length == plen &&
                !memcmp(pp::directory_path(e), path, plen))
                return e;
        if (!mine) {
            mine = static_cast<pp::DirectoryNode *>(
                pp::directory_cache_allocate(sizeof(*mine) + plen + 17));
            mine->hash = h;
            mine->path_length = static_cast<uint32_t>(plen);
            memcpy(pp::directory_path(mine), path, plen);
            memset(pp::directory_path(mine) + plen, 0, 17);
        }
        mine->next = head;
        seen = head;
        if (std::atomic_compare_exchange_strong_explicit(
                b, &head, mine, std::memory_order_acq_rel,
                std::memory_order_acquire))
            return mine;
    }
}

static int directory_state_probe(pp::DirectoryNode *n)
{
    int s = std::atomic_load_explicit(&n->state, std::memory_order_acquire);
    port::FileStat st;

    uint32_t cur = lex::vcache_epoch();

    if (s == pp::PpDirectoryExists)
        return s;
    if (s ==
        pp::PpDirectoryMissing) { /* a directory that was missing may have been made since */
        if (std::atomic_load_explicit(&n->epoch, std::memory_order_relaxed) ==
            cur)
            return s;
        if (!port::path_stat(n->path_length ? pp::directory_path(n) : ".",
                             &st) &&
            port::mode_is_directory(st.st_mode)) {
            std::atomic_store_explicit(&n->state, pp::PpDirectoryExists,
                                       std::memory_order_release);
            return pp::PpDirectoryExists;
        }
        std::atomic_store_explicit(&n->epoch, cur, std::memory_order_relaxed);
        return s;
    }
    if (s == pp::PpDirectoryUnknown &&
        std::atomic_compare_exchange_strong(&n->state, &s,
                                            pp::PpDirectoryProbing)) {
        std::atomic_fetch_add_explicit(&pp::directory_probe_count, 1,
                                       std::memory_order_relaxed);
        if (!port::path_stat(n->path_length ? pp::directory_path(n) : ".",
                             &st) &&
            port::mode_is_directory(st.st_mode)) {
            s = pp::PpDirectoryExists;
        } else {
            s = pp::PpDirectoryMissing;
        }
        std::atomic_store_explicit(&n->epoch, cur, std::memory_order_relaxed);
        std::atomic_store_explicit(&n->state, s, std::memory_order_release);
        return s;
    }
    return pp::PpDirectoryUnknown; /* another thread is probing: don't wait */
}

int directory_exists(const char *path, size_t len)
{
    size_t dl;

    for (dl = len; dl > 0 && path[dl - 1] != '/'; dl--)
        ;
    if (dl <= 1)
        return -1;
    if (pp::directory_state_probe(pp::directory_cache_node_get(path, dl - 1)) ==
        pp::PpDirectoryMissing) {
        return 0;
    }
    return -1;
}

} // namespace pp
