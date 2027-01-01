/* vcc preprocessor: header cache: option signatures, the key table and the #pragma once set */
module;

#include <bit>
#include <string_view>
#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/sync.h"

module pp;

import :internal;

extern "C++" {

static constexpr auto PP_HEADER_CACHE_KEY_TABLE_BITS = 16;

namespace pp
{
static std::array<std::atomic<pp::HeaderCacheKey *>,
                  1u << PP_HEADER_CACHE_KEY_TABLE_BITS>
    header_cache_key_table;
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
        size_t __size = 0;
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

inline constexpr size_t signature_capacity = 1 << 17;

/* text (a null one is empty) and its end, behind the n bytes at b; false if
   it does not fit */
static bool signature_append(char *b, size_t *n, std::string_view text)
{
    const size_t length = text.size();
    if (*n + length + 8 >= signature_capacity)
        return false;
    if (length)
        memcpy(b + *n, text.data(), length);
    b[*n + length] = 0;
    *n += length + 1;
    return true;
}

/* a text that may be missing */
static std::string_view text_or_none(const char *text)
{
    return text ? std::string_view(text) : std::string_view();
}

/* base signature into *sig, prefix ids into psig[0..ndirs]; false if too long */
bool header_cache_signatures_get(const pp::Opts *o, uint32_t *sig,
                                 uint32_t *psig)
{
    char *b = static_cast<char *>(malloc(signature_capacity));
    if (!b)
        common::out_of_memory();
    size_t n = 0;
    bool ok = true;

    n += static_cast<size_t>(snprintf(
             b, 96, "%d %d %d %d %d %d %d %d %d %u", o->nfwdirs,
             o->unsigned_char, o->asm_mode * 2 + o->split_dollars, o->target,
             static_cast<int>(o->warnings.size()) * 4 + o->pedantic_errors * 2 +
                 o->warnings_off,
             o->error_limit, o->trigraphs * 2 + o->no_universal_names,
             o->no_digraphs,
             o->deps * 8 + o->c89 * 4 + o->c23 * 2 + o->fatal_continue +
                 o->cxx * 64,
             o->cxx_dialect * 2 + static_cast<unsigned>(o->no_gnu_library))) +
         1;
    /* -W/-Werror decide which replayed diagnostics are errors */
    for (const diag::WarningChoice &choice : o->warnings) {
        b[n++] = static_cast<char>('0' + static_cast<int>(choice.state));
        ok = signature_append(b, &n, choice.group) && ok;
    }
    for (int i = 0; i < o->nfwdirs; i++)
        ok = signature_append(b, &n, text_or_none(o->fwdirs[i])) && ok;
    ok = signature_append(b, &n, text_or_none(o->cwd)) && ok;
    ok = signature_append(b, &n, text_or_none(o->target_triple)) && ok;
    for (const common::PathPrefix &prefix : o->shown_prefixes) {
        ok = signature_append(b, &n, prefix.from) && ok;
        ok = signature_append(b, &n, prefix.to) && ok;
    }
    *sig = pp::header_cache_signature_intern(b, n);
    n = 0;
    psig[0] = pp::header_cache_signature_intern(b, 0);
    for (int i = 0; i < o->ndirs && ok; i++) {
        /* each directory with whether it is a quote-only and a system directory */
        b[n++] = static_cast<char>('0' + (i < o->nquote) +
                                   2 * (o->nsys1 && i >= o->nsys1 - 1));
        ok = signature_append(b, &n, text_or_none(o->dirs[i])) && ok;
        psig[i + 1] = pp::header_cache_signature_intern(b, n);
    }
    free(b);
    return ok && *sig != PP_HEADER_CACHE_NONE;
}

pp::HeaderCacheKey *header_cache_key_get(uint32_t sig, const lex::File *f,
                                         int32_t sdir, uint32_t nfile,
                                         const char *spath, uint8_t sys,
                                         bool make)
{
    size_t sl = strlen(spath);
    uint64_t h = common::hash_combine(
        common::hash_combine(0, std::bit_cast<uintptr_t>(f)),
        static_cast<uint64_t>(sig) << 40 |
            static_cast<uint64_t>(static_cast<uint32_t>(sdir)) << 16 |
            static_cast<uint64_t>(sys) << 15 | nfile);

    h = common::hash_combine(h, port::intern_hash(spath, sl));
    return common::atomic_table_get(
        pp::header_cache_key_table.data(), PP_HEADER_CACHE_KEY_TABLE_BITS, h,
        1u << PP_HEADER_CACHE_KEY_TABLE_BITS,
        [&](const pp::HeaderCacheKey *e) {
            return e->hash == h && e->f == f && e->signature == sig &&
                   e->search_directory == sdir && e->file_depth == nfile &&
                   e->is_system == sys && !strcmp(e->spath, spath);
        },
        [&]() -> pp::HeaderCacheKey * {
            if (!make)
                return nullptr;
            char *sp = static_cast<char *>(pp::shared_allocate(sl + 1));

            memcpy(sp, spath, sl + 1);
            auto *mine = static_cast<pp::HeaderCacheKey *>(
                pp::shared_allocate(sizeof(pp::HeaderCacheKey)));
            mine->hash = h;
            mine->f = f;
            mine->spath = sp;
            mine->signature = sig;
            mine->file_depth = nfile;
            mine->search_directory = sdir;
            mine->is_system = sys;
            return mine;
        });
}

int once_file_find(const pp::Context *p, const lex::File *f)
{
    /* the same file by any path (symlink, hard link, a/../a): clang's FileEntry */
    for (uint32_t i = 0; i < p->once_files.size(); i++)
        if (p->once_files[i] == f ||
            (f->ino && p->once_files[i]->ino == f->ino &&
             p->once_files[i]->dev == f->dev))
            return static_cast<int>(i);
    return -1;
}

void once_file_add(pp::Context *p, const lex::File *f)
{
    p->once_files.push_back(f);
}

} // namespace pp

} // extern "C++"
