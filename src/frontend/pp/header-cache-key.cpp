/* vcc preprocessor: header cache: option signatures, the key table and the #pragma once set */
#include "port/sync.h"
#include <array>
#include "pp-internal.h"

constexpr auto PP_HEADER_CACHE_KEY_TABLE_BITS = 16;

namespace pp
{
static std::atomic<pp::HeaderCacheKey *>
    header_cache_key_table[1u << PP_HEADER_CACHE_KEY_TABLE_BITS];
size_t header_cache_memory_limit;

/*
 * Signatures.  The base signature is every option that decides what a
 * header does except the macros and the search path; the search path is an
 * input of a region only as far as its lookups went: an entry records how
 * many leading search directories its #include / __has_include lookups
 * depended on (up to the one a file was found in; all of them for a
 * lookup that failed), and matches TUs whose search path starts with the
 * same directories.  (kbuild adds -I for each source directory at the end:
 * that does not split the cache.)
 */
static port::Mutex signature_mutex = PORT_MUTEX_INIT;
static std::array<char *, 1 << 16> signature_strings;
static std::array<size_t, 1 << 16> signature_lengths;
static uint32_t signature_count;

static uint32_t header_cache_signature_intern(char *b, size_t n)
{
    uint32_t r = PP_HEADER_CACHE_NONE;

    port::mutex_lock(&pp::signature_mutex);
    for (uint32_t i = 0; i < pp::signature_count; i++)
        if (pp::signature_lengths[i] == n &&
            !memcmp(pp::signature_strings[i], b, n)) {
            r = i;
            break;
        }
    if (r == PP_HEADER_CACHE_NONE && pp::signature_count < (1 << 16)) {
        size_t __size;
        if (n) {
            __size = n;
        } else {
            __size = 1;
        }
        char *c = static_cast<char *>(malloc(__size));
        if (!c) {
            port::mutex_unlock(&pp::signature_mutex);
            common::out_of_memory();
        }

        memcpy(c, b, n);
        pp::signature_strings[pp::signature_count] = c;
        pp::signature_lengths[pp::signature_count] = n;
        r = pp::signature_count++;
    }
    port::mutex_unlock(&pp::signature_mutex);
    return r;
}

/* base signature into *sig, prefix ids into psig[0..ndirs]; false if too long */
VPRIV bool header_cache_signatures_get(const pp::Opts *o, uint32_t *sig,
                                       uint32_t *psig)
{
    char *b = static_cast<char *>(malloc(1 << 17));
    if (!b)
        common::out_of_memory();
    size_t n = 0;
    bool ok = true;

#define SIGS(x)                                                                \
    do {                                                                       \
        const char *s_ = (x) ? (x) : "";                                       \
        size_t l_ = strlen(s_);                                                \
        if (n + l_ + 8 < (1 << 17)) {                                          \
            memcpy(b + n, s_, l_);                                             \
            n += l_;                                                           \
            b[n++] = 0;                                                        \
        } else                                                                 \
            ok = false;                                                        \
    } while (0)
    n += static_cast<size_t>(snprintf(b, 64, "%d %d %d %d %d %d %d %d %d",
                                      o->nfwdirs, o->unsigned_char, o->asm_mode,
                                      o->target, o->nwargs, o->error_limit,
                                      o->trigraphs, o->no_digraphs,
                                      o->deps * 8 + o->c89 * 4 + o->c23 * 2 +
                                          o->fatal_continue + o->cxx * 64)) +
         1;
    for (int i = 0; i < o->nwargs;
         i++) /* -W/-Werror decide which replayed diagnostics are errors */
        SIGS(o->wargs[i]);
    for (int i = 0; i < o->nfwdirs; i++)
        SIGS(o->fwdirs[i]);
    SIGS(o->cwd);
    SIGS(o->prefix_from);
    SIGS(o->prefix_to);
    *sig = pp::header_cache_signature_intern(b, n);
    n = 0;
    psig[0] = pp::header_cache_signature_intern(b, 0);
    for (int i = 0; i < o->ndirs && ok; i++) {
        /* each directory with whether it is a quote-only and a system directory */
        b[n++] = static_cast<char>('0' + (i < o->nquote) +
                                   2 * (o->nsys1 && i >= o->nsys1 - 1));
        SIGS(o->dirs[i]);
        psig[i + 1] = pp::header_cache_signature_intern(b, n);
    }
#undef SIGS
    free(b);
    return ok && *sig != PP_HEADER_CACHE_NONE;
}

VPRIV pp::HeaderCacheKey *header_cache_key_get(uint32_t sig, const lex::File *f,
                                               int32_t sdir, uint32_t nfile,
                                               const char *spath, uint8_t sys,
                                               bool make)
{
    size_t sl = strlen(spath);
    uint64_t h = (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(f)) *
                  0x9E3779B97F4A7C15ull) ^
                 (static_cast<uint64_t>(sig) << 40 |
                  static_cast<uint64_t>(static_cast<uint32_t>(sdir)) << 16 |
                  static_cast<uint64_t>(sys) << 15 | nfile);
    pp::HeaderCacheKey *mine = nullptr;

    h = (h ^ common::intern_hash(spath, sl)) * 0xff51afd7ed558ccdull;
    h ^= h >> 29;
    for (uint32_t i = static_cast<uint32_t>(
                      h >> (64 - PP_HEADER_CACHE_KEY_TABLE_BITS)),
                  k = 0;
         k < (1u << PP_HEADER_CACHE_KEY_TABLE_BITS);
         i = (i + 1) & ((1u << PP_HEADER_CACHE_KEY_TABLE_BITS) - 1), k++) {
        pp::HeaderCacheKey *e = std::atomic_load_explicit(
            &pp::header_cache_key_table[i], std::memory_order_acquire);

        if (!e) {
            if (!make)
                return nullptr;
            if (!mine) {
                char *sp = static_cast<char *>(pp::shared_allocate(sl + 1));

                memcpy(sp, spath, sl + 1);
                mine = static_cast<pp::HeaderCacheKey *>(
                    pp::shared_allocate(sizeof(*mine)));
                mine->hash = h;
                mine->f = f;
                mine->spath = sp;
                mine->signature = sig;
                mine->file_depth = nfile;
                mine->search_directory = sdir;
                mine->is_system = sys;
            }
            if (std::atomic_compare_exchange_strong_explicit(
                    &pp::header_cache_key_table[i], &e, mine,
                    std::memory_order_acq_rel, std::memory_order_acquire))
                return mine;
        }
        if (e->hash == h && e->f == f && e->signature == sig &&
            e->search_directory == sdir && e->file_depth == nfile &&
            e->is_system == sys && !strcmp(e->spath, spath))
            return e;
    }
    return nullptr;
}

VPRIV int once_file_find(const pp::Context *p, const lex::File *f)
{
    /* the same file by any path (symlink, hard link, a/../a): clang's FileEntry */
    for (uint32_t i = 0; i < p->once_file_count; i++)
        if (p->once_files[i] == f ||
            (f->ino && p->once_files[i]->ino == f->ino &&
             p->once_files[i]->dev == f->dev))
            return static_cast<int>(i);
    return -1;
}

VPRIV void once_file_add(pp::Context *p, const lex::File *f)
{
    if (p->once_file_count == p->once_file_capacity) {
        const auto **n = static_cast<const lex::File **>(common::arena_alloc(
            &p->permanent_region,
            2 * p->once_file_capacity * sizeof(const lex::File *)));

        memcpy(n, p->once_files, p->once_file_count * sizeof(*n));
        p->once_files = n;
        p->once_file_capacity *= 2;
    }
    p->once_files[p->once_file_count++] = f;
}

} // namespace pp
