/* vcc preprocessor: include search, entering files, #include */
module;

#include <bit>

#include "port/sync.h"

#include "common/hash-table.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/*
 * Include resolution, process-wide.  A lookup's answer depends only on the
 * options' signature (cwd, frameworks, ...), the mode (where the search
 * starts, angled, include_next), the includer's directory (quoted), the name
 * and the search directories it looked at: the ones up to where it found
 * the file (all if not found), whose prefix signature (psig) it keeps.
 * Files never change under the token cache (lex_file_get caches misses too).
 * Kbuild puts the per-directory -I last, so one entry serves every TU.  A
 * warm lookup is one probe instead of a path build, directory-cache probe
 * and token-cache probe per search directory.
 *
 * The key also holds the whole search path's id (fsig): meson puts each
 * target's own -I first, so the prefix an answer depends on differs per
 * target anyway, and without fsig the entries of hundreds of targets for
 * the same header shared one hash and one probe cluster (PostgreSQL: 175
 * probes per lookup, half of them same-key entries for other targets).
 */
struct IncludeAnswer {
    uint64_t hash;
    uint32_t signature, search_path_signature, key_length;
    int32_t mode;                  /* start * 4 + angled * 2 + next */
    uint32_t used, used_signature; /* directories looked at, psig[used] */
    int32_t search_directory;
    uint32_t epoch; /* the cache epoch (lex.h) it was computed in */
    const lex::File *f;
    const char *path;
    /* includer's directory, '\0', name; zero padded to 8 */
};

static inline const char *include_answer_key(const struct pp::IncludeAnswer *p)
{
    return reinterpret_cast<const char *>(p + 1);
}

char *string_copy(pp::Context *p, const char *s, size_t n)
{
    char *d =
        static_cast<char *>(common::region_alloc(&p->permanent_region, n + 1));

    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

std::atomic<unsigned long> include_lookup_count;
std::atomic<unsigned long> include_guard_skip_count; /* VXX_TIME */

/*
 * The file at a candidate path, if any: misses in missing directories cost
 * no syscall.  A directory is looked at once per process (dircache.c), so
 * it must not appear during a build: kbuild and meson both create every
 * build-tree directory an include search can look in before compiling
 * (PostgreSQL: all of them exist right after `meson setup`).
 */
static const lex::File *path_try_inner(const char *cwd, const char *path,
                                       size_t len)
{
    static std::atomic<int> off_ = -1;
    int off = std::atomic_load_explicit(&off_, std::memory_order_relaxed);

    if (off < 0)
        std::atomic_store_explicit(&off_,
                                   off = getenv("VXX_NODIRCACHE") != nullptr,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::include_lookup_count, 1,
                                   std::memory_order_relaxed);
    const lex::File *f = nullptr;

    if (!off && (!cwd || port::path_is_absolute(path)) &&
        !pp::directory_exists(path, len)) {
        std::atomic_fetch_add_explicit(&pp::include_guard_skip_count, 1,
                                       std::memory_order_relaxed);
        return nullptr;
    }
    if (cwd && !port::path_is_absolute(path)) {
        char abs[8192];
        size_t cl = strlen(cwd);

        if (cl + len + 2 > sizeof(abs))
            return nullptr;
        memcpy(abs, cwd, cl);
        abs[cl] = '/';
        memcpy(abs + cl + 1, path, len);
        abs[cl + 1 + len] = 0;
        /* relative -I (meson): the same skip, on the joined path */
        if (!off && !pp::directory_exists(abs, cl + 1 + len)) {
            std::atomic_fetch_add_explicit(&pp::include_guard_skip_count, 1,
                                           std::memory_order_relaxed);
            return nullptr;
        }
        return lex::file_get(abs, cl + 1 + len);
    }
    f = lex::file_get(path, len);
    return f;
}

/* what of the options decides how text is lexed */
uint32_t lexing_dialect(const pp::Opts *o)
{
    const lex::IdentifierCharacters allowed = pp::identifier_characters(o);
    return uint32_t{o->no_digraphs != 0} |
           uint32_t{allowed.universal_names} << 1 |
           uint32_t{allowed.mathematical} << 2 |
           uint32_t{pp::digit_separators(o)} << 3 |
           uint32_t{o->split_dollars != 0} << 4 |
           uint32_t{o->trigraphs != 0} << 5 | uint32_t{o->c89 != 0} << 6 |
           uint32_t{o->cxx != 0} << 7;
}

/* `f` with the tokens that the options' dialect has; itself, when these are
   the same */
const lex::File *lexing_convert(const pp::Opts *o, const lex::File *f)
{
    if (o->no_digraphs)
        f = lex::file_without_digraphs(f);
    f = lex::file_identifier_characters(f, pp::identifier_characters(o),
                                        !o->no_digraphs);
    /* (after those that lex the file's own bytes, where the separators are) */
    if (pp::digit_separators(o))
        f = lex::file_digit_separators_join(f, pp::identifier_characters(o));
    /* (last: what is before it lexes the text again) */
    if (o->split_dollars)
        f = lex::file_dollars_split(f);
    return f;
}

/* a source file in the dialect: its trigraphs and C89's comments too */
const lex::File *file_convert(const pp::Opts *o, const lex::File *f)
{
    if (o->trigraphs)
        f = lex::file_trigraphs_replace(f, o->cxx != 0);
    if (o->c89)
        f = lex::file_c89_convert(f);
    return pp::lexing_convert(o, f);
}

/* the copies that file_convert made of the lexer's cached files, which are as
   lasting as those: one for each dialect, not for each time it is included */
static port::Mutex dialect_files_lock = PORT_MUTEX_INIT;
static common::Owned<common::unordered_map<uint64_t, const lex::File *>>
    dialect_files;

static const lex::File *file_in_dialect(const pp::Opts *o, const lex::File *f)
{
    /* (a fuzzer's files come and go, and their addresses with them) */
    if (lex::file_get_hook) [[unlikely]]
        return pp::file_convert(o, f);
    /* (an address has 56 bits at most) */
    const uint64_t key = static_cast<uint64_t>(std::bit_cast<uintptr_t>(f))
                             << 8 |
                         pp::lexing_dialect(o);
    {
        const port::Lock lock(dialect_files_lock);
        const auto found = dialect_files.find(key);
        if (found != dialect_files.end())
            return found->second;
    }
    /* (also that there is nothing to convert: it takes a scan of the file) */
    const lex::File *made = pp::file_convert(o, f);
    const port::Lock lock(dialect_files_lock);
    return dialect_files.try_emplace(key, made).first->second;
}

const lex::File *path_try(const pp::Opts *o, const char *path, size_t len)
{
    const lex::File *f = pp::path_try_inner(o->cwd, path, len);

    if (!f && o->absent) [[unlikely]]
        o->absent->push_back(strdup(path));
    return f ? pp::file_in_dialect(o, f) : nullptr;
}

static const lex::File *
include_find_inner(pp::Context *p, const pp::PpContext *from, const char *name,
                   size_t nlen, bool angled, bool next, int32_t *sdir,
                   const char **path, uint32_t *used)
{
    char buf[4096];
    const lex::File *f = nullptr;
    int32_t start = 0;

    *sdir = -1;
    *used = 0;
    if (nlen + 2 >= sizeof(buf))
        return nullptr;
    if (port::path_is_absolute(name)) {
        memcpy(buf, name, nlen);
        buf[nlen] = 0;
        *path = pp::string_copy(p, buf, nlen);
        return pp::path_try(p->options, buf, nlen);
    }
    if (next && from && from->search_directory < 0)
        next =
            false; /* #include_next outside the search path: a normal search */
    if (!angled && !next) {
        const char *fp = nullptr;
        if (from && from->lex_file != p->builtin_file) {
            fp = from->spelled_path;
        } else {
            fp = "./";
        }
        const char *sl = port::path_last_separator(fp);
        size_t dl = 0;
        if (sl) {
            dl = static_cast<size_t>(sl - fp) + 1;
        } else {
            dl = 0;
        }

        if (!sl && fp[0])
            fp = "./",
            dl =
                2; /* clang: the includer's directory, "." spelled out (-include's too) */
        if (dl + nlen + 1 < sizeof(buf)) {
            memcpy(buf, fp, dl);
            memcpy(buf + dl, name, nlen);
            buf[dl + nlen] = 0;
            if ((f = pp::path_try(p->options, buf, dl + nlen))) {
                *path = pp::string_copy(p, buf, dl + nlen);
                return f;
            }
        }
    }
    if (next) {
        start = from->search_directory + 1;
    } else if (angled) {
        start = p->options->nquote;
    } else {
        start = 0;
    }
    for (int32_t k = start; k < p->options->ndirs; k++) {
        const char *d = p->options->dirs[k];
        size_t dl = strlen(d), l = 0;

        if (dl + nlen + 2 >= sizeof(buf))
            continue;
        memcpy(buf, d, dl);
        l = dl;
        if (l && buf[l - 1] != '/')
            buf[l++] = '/';
        memcpy(buf + l, name, nlen);
        l += nlen;
        buf[l] = 0;
        if ((f = pp::path_try(p->options, buf, l))) {
            *sdir = k;
            *path = pp::string_copy(p, buf, l);
            *used = static_cast<uint32_t>(k) + 1;
            return f;
        }
    }
    *used = static_cast<uint32_t>(p->options->ndirs); /* not in any of them */
    /* frameworks: <Fw/h.h> -> DIR/Fw.framework/Headers/h.h */
    if (angled && !next) {
        const char *sl = static_cast<const char *>(memchr(name, '/', nlen));

        for (int k = 0; sl && k < p->options->nfwdirs; k++) {
            int l = snprintf(
                buf, sizeof(buf), "%s/%.*s.framework/Headers/%.*s",
                p->options->fwdirs[k], static_cast<int>(sl - name), name,
                static_cast<int>(nlen - static_cast<size_t>(sl - name) - 1),
                sl + 1);

            if (l > 0 && static_cast<size_t>(l) < sizeof(buf) &&
                (f = pp::path_try(p->options, buf, static_cast<size_t>(l)))) {
                *path = pp::string_copy(p, buf, static_cast<size_t>(l));
                *sdir = -2;
                return f;
            }
        }
    }
    return nullptr;
}

static constexpr auto PP_INCLUDE_ANSWER_TABLE_BITS = 17;
static std::atomic<pp::IncludeAnswer *>
    include_answer_table[1u << PP_INCLUDE_ANSWER_TABLE_BITS];
static std::atomic<uint32_t> include_answer_count;

static inline bool include_answer_matches(const pp::IncludeAnswer *e,
                                          uint64_t h, uint32_t sig,
                                          uint32_t fsig, int32_t mode,
                                          const char *k, size_t kl)
{
    return e->hash == h && e->signature == sig &&
           e->search_path_signature == fsig && e->mode == mode &&
           e->key_length == kl && !memcmp(pp::include_answer_key(e), k, kl);
}

/* e's answer holds for p: the directories it looked at are p's */
static inline bool include_answer_is_valid(const pp::Context *p,
                                           const pp::IncludeAnswer *e)
{
    return e->used <= static_cast<uint32_t>(p->options->ndirs) &&
           p->search_path_signatures[e->used] == e->used_signature &&
           e->epoch == lex::vcache_epoch();
}

/* the search path prefix the lookup depended on is an input of the open regions */
static inline void include_search_prefix_record(pp::Context *p, uint32_t used)
{
    if (p->recording.on) [[unlikely]]
        for (int i = 0; i < p->recording.level_count; i++)
            p->recording.levels[i].ndirs =
                std::max(p->recording.levels[i].ndirs, used);
}

/* the lookup's mode and, for a quoted one, the includer's directory (*fp, *dl) */
static inline int32_t include_lookup_mode(const pp::Context *p,
                                          const pp::PpContext *from,
                                          bool angled, bool next,
                                          const char **fp, size_t *dl)
{
    bool lex_character_next = next && from->search_directory >= 0;
    int32_t start = 0;
    if (lex_character_next) {
        start = from->search_directory + 1;
    } else if (angled) {
        start = p->options->nquote;
    } else {
        start = 0;
    }

    *fp = "", *dl = 0;
    if (!angled && !lex_character_next) {
        *fp = from->lex_file != p->builtin_file ? from->spelled_path : "",
        *dl = from->lex_file != p->builtin_file ? from->spelled_directory_length
                                                : 0;
        if (!*dl)
            *fp = "./",
            *dl = 2; /* as pp_include_find_inner spells it (-include's too) */
    }
    return start * 4 + angled * 2 + lex_character_next;
}

/* is a header found in search directory sdir in a system directory (pp_include_system_kind without the includer's case) */
static inline uint8_t include_directory_is_system(const pp::Context *p,
                                                  int32_t sdir)
{
    return sdir == -2 ||
           (sdir >= 0 && p->options->nsys1 && sdir >= p->options->nsys1 - 1);
}

/* the innermost recording level made a lookup that depended on the first used search directories */
static void include_lookup_record(pp::Context *p, const pp::PpContext *from,
                                  const char *name, size_t nlen, bool angled,
                                  bool next, const lex::File *f, int32_t sdir,
                                  const char *path)
{
    pp::Recording *r = &p->recording;
    pp::HeaderCacheLookup *l = nullptr;

    if (r->lookup_count >= PP_HEADER_CACHE_LOOKUP_MAX || nlen >= 4096) {
        pp::header_cache_region_reject(p, __LINE__);
        return;
    }
    l = &r->lookups[r->lookup_count++];
    *l = VCC_LITERAL(
        pp::HeaderCacheLookup, pp::string_copy(p, name, nlen),
        from ? from->spelled_path : nullptr, f ? path : nullptr, f,
        from ? from->search_directory : -1, f ? sdir : -1, (uint32_t)nlen,
        from ? from->spelled_directory_length : 0, angled, next,
        from && from->lex_file == p->builtin_file,
        (uint8_t)(f ? pp::include_directory_is_system(p, sdir) : 0));
}

static const lex::File *
include_find_at(pp::Context *p, const pp::PpContext *from, const char *name,
                size_t nlen, bool angled, bool next, int32_t *sdir,
                const char **path, const pp::IncludeAnswer **ie,
                uint32_t *usedp);

/* *ie: the cache entry of the answer, if it has one */
const lex::File *include_find(pp::Context *p, const pp::PpContext *from,
                              const char *name, size_t nlen, bool angled,
                              bool next, int32_t *sdir, const char **path,
                              const pp::IncludeAnswer **ie)
{
    uint32_t used = 0;
    const lex::File *f = pp::include_find_at(p, from, name, nlen, angled, next,
                                             sdir, path, ie, &used);

    pp::include_search_prefix_record(p, used);
    if (p->recording.on && used) [[unlikely]]
        pp::include_lookup_record(p, from, name, nlen, angled, next, f, *sdir,
                                  *path);
    return f;
}

/* each of e's own lookups that depended on the search directories gives the same answer here */
bool header_cache_lookups_match(pp::Context *p, const pp::HeaderCacheEntry *e)
{
    for (uint32_t i = 0; i < e->lookup_count; i++) {
        const pp::HeaderCacheLookup *l = &e->lookups[i];
        pp::PpContext fc{};
        int32_t sd = -1;
        const char *path = nullptr;
        uint32_t used = 0;
        const lex::File *f = nullptr;

        if (l->from) {
            memset(&fc, 0, sizeof(fc));
            if (l->from_builtin) {
                fc.lex_file = p->builtin_file;
            } else {
                fc.lex_file = nullptr;
            }
            fc.spelled_path = l->from,
            fc.spelled_directory_length = l->from_directory_length,
            fc.search_directory = l->from_search_directory;
        }
        pp::PpContext *from_2 = nullptr;
        if (l->from) {
            from_2 = &fc;
        } else {
            from_2 = nullptr;
        }
        f = pp::include_find_at(p, from_2, l->name, l->name_length, l->angled,
                                l->next, &sd, &path, nullptr, &used);
        if (f != l->f)
            return false;
        if (f && (sd != l->search_directory ||
                  pp::include_directory_is_system(p, sd) != l->is_system ||
                  strcmp(path, l->path)))
            return false;
    }
    return true;
}

static const lex::File *
include_find_at(pp::Context *p, const pp::PpContext *from, const char *name,
                size_t nlen, bool angled, bool next, int32_t *sdir,
                const char **path, const pp::IncludeAnswer **ie,
                uint32_t *usedp)
{
    uint32_t used = 0, i = 0, sig = p->options_signature, fsig = 0;
    const lex::File *f = nullptr;
    char kb[4096 + 16];
    const char *fp = nullptr;
    size_t dl = 0, kl = 0, kp = 0;
    int32_t mode = 0;
    pp::IncludeAnswer *e = nullptr, *old = nullptr;
    std::atomic<pp::IncludeAnswer *> *stale = nullptr;
    uint32_t ep = 0;
    uint64_t h = 0, w = 0;

    if (ie)
        *ie = nullptr;
    if (port::path_is_absolute(name) || sig == PP_HEADER_CACHE_NONE || !from ||
        nlen >= 2048)
        goto slow;
    mode = pp::include_lookup_mode(p, from, angled, next, &fp, &dl);
    if (dl >= 2048)
        goto slow;
    memcpy(kb, fp, dl);
    kb[dl] = 0;
    memcpy(kb + dl + 1, name, nlen);
    kl = dl + 1 + nlen;
    kp = (kl + 8) & ~static_cast<size_t>(7);
    memset(kb + kl, 0, 8);
    fsig = p->search_path_signatures[p->options->ndirs];
    h = common::hash_combine(
        fsig, static_cast<uint64_t>(sig) << 32 ^
                  (static_cast<uint64_t>(static_cast<uint32_t>(mode)) << 17) ^
                  kl);
    for (size_t j = 0; j < kp; j += 8) {
        memcpy(&w, kb + j, 8);
        h = common::hash_combine(h, w);
    }
    ep = lex::vcache_epoch();
    for (i = static_cast<uint32_t>(h >> (64 - PP_INCLUDE_ANSWER_TABLE_BITS));;
         i = (i + 1) & ((1u << PP_INCLUDE_ANSWER_TABLE_BITS) - 1)) {
        e = std::atomic_load_explicit(&pp::include_answer_table[i],
                                      std::memory_order_acquire);
        if (!e)
            break;
        if (pp::include_answer_matches(e, h, sig, fsig, mode, kb, kl)) {
            if (pp::include_answer_is_valid(p, e))
                goto hit;
            if (e->epoch != ep &&
                !stale) /* an answer of an older epoch: replaced below */
                stale = &pp::include_answer_table[i], old = e;
        }
    }
    f = pp::include_find_inner(p, from, name, nlen, angled, next, sdir, path,
                               &used);
    if (p->search_path_signatures[used] == PP_HEADER_CACHE_NONE ||
        (!stale && std::atomic_fetch_add(&pp::include_answer_count, 1) >=
                       (3u << PP_INCLUDE_ANSWER_TABLE_BITS) / 4))
        goto done;
    {
        size_t pl = 0;
        if (f) {
            pl = strlen(*path);
        } else {
            pl = 0;
        }
        auto *m = static_cast<pp::IncludeAnswer *>(
            pp::shared_allocate(sizeof(pp::IncludeAnswer) + kp + pl + 1));

        m->hash = h, m->signature = sig, m->search_path_signature = fsig,
        m->key_length = static_cast<uint32_t>(kl), m->mode = mode;
        m->used = used, m->used_signature = p->search_path_signatures[used],
        m->search_directory = *sdir, m->f = f;
        m->epoch = ep;
        memcpy((reinterpret_cast<char *>(m + 1)), kb, kp);
        m->path = nullptr;
        if (f) {
            memcpy((reinterpret_cast<char *>(m + 1)) + kp, *path, pl + 1);
            m->path = (reinterpret_cast<char *>(m + 1)) + kp;
        }
        if (stale && std::atomic_compare_exchange_strong_explicit(
                         stale, &old, m, std::memory_order_acq_rel,
                         std::memory_order_acquire)) {
            e = m;
            goto hit;
        }
        for (;; i = (i + 1) & ((1u << PP_INCLUDE_ANSWER_TABLE_BITS) - 1)) {
            e = nullptr;
            if (std::atomic_compare_exchange_strong_explicit(
                    &pp::include_answer_table[i], &e, m,
                    std::memory_order_acq_rel, std::memory_order_acquire)) {
                e = m;
                break;
            }
            if (pp::include_answer_matches(e, h, sig, fsig, mode, kb, kl) &&
                pp::include_answer_is_valid(p, e))
                break; /* another thread's: the same answer */
        }
    }
hit:
    f = e->f, *sdir = e->search_directory, *path = e->path, used = e->used;
    if (ie)
        *ie = e;
    goto done;
slow:
    f = pp::include_find_inner(p, from, name, nlen, angled, next, sdir, path,
                               &used);
done:
    *usedp = used;
    return f;
}

/* `name` as __FILE__ has it ([ext] -fmacro-prefix-map): itself, or a copy with
   another start */
static const char *shown_path(pp::Context *p, const char *name)
{
    const auto [start, rest] =
        common::path_shown(p->options->shown_prefixes, name);
    if (rest.data() == name && start.empty())
        return name;
    char *shown = static_cast<char *>(common::region_alloc(
        &p->permanent_region, start.size() + rest.size() + 1));
    memcpy(shown, start.data(), start.size());
    memcpy(shown + start.size(), rest.data(), rest.size() + 1);
    return shown;
}

static void file_entry_add(pp::Context *p, pp::PpContext *c, const lex::File *f,
                           const char *name)
{
    pp::FileEntry *e = &p->files[p->file_count];

    e->spelled_path = name;
    name = shown_path(p, name);
    const size_t nl = strlen(name);
    e->location_base = p->next_location_base;
    e->diagnostic_state = p->diagnostics.pragma_state;
    e->lex_file = f;
    e->skeleton = c->skeleton;
    e->name = name;
    e->name_length = static_cast<uint32_t>(nl);
    c->file_index = p->file_count++;
    c->location = e->location_base;
    p->next_location_base += f->size + 1;
}

uint32_t source_add(pp::Context *p, const char *name, const char *text,
                    size_t size)
{
    pp::FileEntry *e = &p->files[p->file_count++];
    const char *copy = pp::string_copy(p, name, strlen(name));

    memset(e, 0, sizeof(*e));
    e->lex_file = lex::file_from_text(copy, text, size);
    e->name = copy;
    e->name_length = static_cast<uint32_t>(strlen(copy));
    bool fresh = false;
    e->skeleton = pp::skeleton_get(e->lex_file, &fresh); /* (its lines) */
    /* (no spelled_path: not a dependency) */
    e->location_base = p->next_location_base;
    e->diagnostic_state = p->diagnostics.pragma_state;
    p->next_location_base += e->lex_file->size + 1;
    return e->location_base;
}

void source_line_mark(pp::Context *p, uint32_t base, uint32_t offset,
                      uint32_t physical_line, uint32_t line, const char *name)
{
    const pp::FileEntry *e = pp::location_file_entry(p, base);
    pp::LineMark *m =
        pp::line_mark_add(p, static_cast<uint32_t>(e - p->files), offset);
    if (!m)
        return;
    m->physical_line = physical_line;
    m->line = line;
    m->name = nullptr;
    m->system = pp::LineMarkSystem::None;
    if (name) {
        m->name = pp::string_copy(p, name, strlen(name));
        m->name_length = static_cast<uint32_t>(strlen(name));
    }
}

/* a file skipped by its include guard or #pragma once: still a dependency,
 * under this spelling (clang's FileSkipped).  An entry with no file and a
 * one-byte span holds no location (pp_location_file_entry passes over it). */
/* would clang skip f by its guard: it learns a guard at the end of the file,
 * so f must have been read to its end in this TU (not open now).  Otherwise
 * clang enters f, and -H shows it. */
static bool include_guard_is_known(const pp::Context *p, const lex::File *f)
{
    bool seen = false;

    /* clang: an entry whose #ifndef found its macro undefined (one that found it defined, its
	   body skipped, does not make the guard known: Preprocessor::HandleIfdefDirective) */
    for (uint32_t i = 0; i < p->file_count && !seen; i++)
        seen = p->files[i].lex_file == f && p->files[i].guard_open;
    for (int i = 0; i < p->context_depth && seen; i++)
        if (p->contexts[i].type == pp::PpContextFile &&
            p->contexts[i].lex_file == f)
            return false;
    return seen;
}

/* -H: ". path" with a dot per level, as clang (files -include names are not shown); `skipped`: a file its
 * guard or #pragma once leaves out, which has no context */
static void include_show(pp::Context *p, const char *path, bool skipped)
{
    int depth = p->context_depth + static_cast<int>(skipped);
    auto d = static_cast<uint32_t>(skipped);

    for (int i = 0; i < p->context_depth; i++) {
        if (p->contexts[i].type == pp::PpContextFile &&
            p->contexts[i].lex_file == p->builtin_file && i + 1 < depth - 1)
            return; /* inside an -include'd file */
        d += p->contexts[i].type == pp::PpContextFile &&
             p->contexts[i].lex_file != p->builtin_file;
    }
    int fd = p->options->listing_fd;
    if (fd < 0)
        fd = p->options->errfd ? p->options->errfd : 2;
    int selected = 0;
    if (d > 1) {
        selected = static_cast<int>(d - 1);
    } else {
        selected = 1;
    }
    std::array<char, 4096 + 128> line{}; /* 64 dots, a path of PATH_MAX, \n */
    int len = snprintf(
        line.data(), line.size(), "%.*s %s\n", selected,
        "................................................................",
        path);

    if (len > 0)
        port::file_write_bytes(
            fd, line.data(),
            std::min(static_cast<size_t>(len), line.size() - 1));
}

/* -H -fshow-skipped-includes */
static void skipped_include_show(pp::Context *p, const pp::PpContext *from,
                                 const char *path)
{
    if (p->options->show_includes && p->options->show_skipped_includes &&
        from && from->lex_file != p->builtin_file)
        pp::include_show(p, path, true);
}

/* is a header found in search directory sdir a system header (-1: the includer's
 * directory): 1, 2 for an extern "C" one */
uint8_t include_system_kind(pp::Context *p, int32_t sdir)
{
    const pp::PpContext *from = pp::file_context_current(p);

    uint8_t s = from ? p->files[from->file_index].is_system : 0,
            d = 0; /* clang: the includer's, if higher */

    if (sdir >= 0 && p->options->nsys1 && sdir >= p->options->nsys1 - 1)
        d = 1 + (sdir >= p->options->xc0 &&
                 sdir < p->options->xc1); /* 2: extern "C" */
    else if (sdir == -2)
        d = 1;
    else if (sdir != -1)
        return 0;
    if (d > s) {
        return d;
    }
    return s;
}

void dependency_add(pp::Context *p, const char *path, uint8_t sys)
{
    pp::FileEntry *e = &p->files[p->file_count++];

    memset(e, 0, sizeof(*e));
    e->spelled_path = path;
    e->name = "";
    e->is_system = sys;
    e->location_base = p->next_location_base++;
}

void dependency_main_set(pp::Context *p, const char *path)
{
    for (uint32_t i = 0; i < p->file_count; i++)
        if (p->files[i].lex_file != p->builtin_file) {
            p->files[i].spelled_path = pp::string_copy(p, path, strlen(path));
            return;
        }
}

void dependency_note(pp::Context *p, const char *path, int system)
{
    if (p->options->deps)
        pp::dependency_add(p, pp::string_copy(p, path, strlen(path)),
                           static_cast<uint8_t>(system != 0));
}

/*
 * Read-ahead for a file entered for the first time: the first candidate of
 * each unconditional #include "x" / <x> (the includer's directory, or the
 * first search directory that exists) goes to the token cache's I/O
 * threads, so that opening and reading it is off this thread by the time
 * the lookup gets there.  The lookup tries that path first anyway: no extra
 * I/O.  VXX_NOPREFETCH=1 turns it off.
 */
static int prefetch_enabled = -1;

static void include_prefetch(pp::Context *p, const pp::PpContext *c)
{
    const pp::Skeleton *fi = c->skeleton;
    const lex::Token *vt = c->lexed_tokens;
    const char *cwd = p->options->cwd;
    size_t cl = 0;
    if (cwd) {
        cl = strlen(cwd);
    } else {
        cl = 0;
    }
    char buf[4096 + 16];

    if (cl + 1 >= 2048)
        return;
    if (cwd) {
        memcpy(buf, cwd, cl);
        buf[cl++] = '/';
    }
    for (uint32_t k = 0, depth = 0; k < fi->directive_count; k++) {
        const pp::DirectiveSpan *d = &fi->directives[k];
        uint32_t b = d->hash_token + 2, j = 0;
        const char *name = nullptr, *fp = nullptr;
        size_t nl = 0, dl = 0;
        bool angled = false;
        int32_t mode = 0, n = 0;

        if (d->kind == pp::PpDirectiveIf || d->kind == pp::PpDirectiveIfdef ||
            d->kind == pp::PpDirectiveIfndef)
            depth++;
        else if (d->kind == pp::PpDirectiveEndif && depth)
            depth--;
        /* unconditional ones only (inside the include guard): others may not be wanted */
        if ((d->kind != pp::PpDirectiveInclude &&
             d->kind != pp::PpDirectiveIncludeNext &&
             d->kind != pp::PpDirectiveImport) ||
            b >= d->end_token || depth != (fi->guard_macro ? 1u : 0u))
            continue;
        if (vt[b].kind == lex::LexTokenString &&
            !(vt[b].flags & lex::LexTokenFlagSpliced) && vt[b].len > 2) {
            name = c->source + vt[b].off + 1;
            nl = vt[b].len - 2;
            angled = false;
        } else if (vt[b].kind == lex::LexTokenLess) {
            for (j = b + 1;
                 j < d->end_token && vt[j].kind != lex::LexTokenGreater; j++)
                ;
            if (j == d->end_token)
                continue;
            name = c->source + vt[b].off + 1;
            nl = vt[j].off - vt[b].off - 1;
            angled = true;
        } else {
            continue;
        }
        if (!nl || nl >= 1024 || port::path_is_absolute(name) ||
            memchr(name, '\n', nl))
            continue;
        mode = pp::include_lookup_mode(
            p, c, angled, d->kind == pp::PpDirectiveIncludeNext, &fp, &dl);
        if (!angled && !(mode & 1)) {
            size_t o = 0;
            if (cwd && !port::path_is_absolute(fp)) {
                o = cl;
            } else {
                o = 0;
            }

            if (o + dl + nl < 4096) {
                memcpy(buf + o, fp, dl);
                memcpy(buf + o + dl, name, nl);
                buf[o + dl + nl] = 0;
                if (pp::directory_exists(buf, o + dl + nl)) {
                    lex::file_prefetch(buf, o + dl + nl);
                    n++;
                }
            }
        }
        for (int32_t i = mode >> 2; i < p->options->ndirs && n < 1; i++) {
            const char *dd = p->options->dirs[i];
            size_t l = strlen(dd),
                   o = cwd && !port::path_is_absolute(dd) ? cl : 0;

            if (o + l + nl + 2 >= 4096)
                continue;
            memcpy(buf + o, dd, l);
            if (l && dd[l - 1] != '/')
                buf[o + l++] = '/';
            memcpy(buf + o + l, name, nl);
            buf[o + l + nl] = 0;
            if (pp::directory_exists(buf, o + l + nl)) {
                lex::file_prefetch(buf, o + l + nl);
                n++;
            }
        }
    }
}

void file_enter(pp::Context *p, const lex::File *f, const char *path,
                int32_t sdir)
{
    bool fresh = false;
    const pp::Skeleton *fi = pp::skeleton_get(f, &fresh);
    const pp::PpContext *from = pp::file_context_current(p);
    pp::HeaderCacheKey *k = nullptr;
    uint8_t sys = 0;
    int oi = 0;
    pp::PpContext *c = nullptr;

    if (p->contained.on && from && !pp::contained_enters(p, f, path, sdir))
        return;
    sys = pp::include_system_kind(p, sdir);
    /* an -include behind the precompiled header */
    if (from && from->lex_file == p->builtin_file && !p->precompiled_end &&
        from->index &&
        from->lexed_tokens[from->index - 1].off >=
            p->options->predef_precompiled)
        p->precompiled_end = p->next_location_base;
    if (p->prefix && from && f != p->builtin_file) [[unlikely]]
        pp::prefix_included(p, from, f, path, sys, sdir);
    /* (the main file is entered whatever a prefix has defined or marked) */
    if (p->file_context_count && fi->guard_macro &&
        pp::macro_guard_is_defined(p, fi->guard_macro) &&
        !((p->options->show_includes || p->output_text_mode) &&
          !pp::include_guard_is_known(p, f))) [[unlikely]] {
        if (p->prefix) [[unlikely]]
            pp::prefix_reached(p, f, path, sys, sdir, true);
        if (p->options->deps)
            pp::dependency_add(p, path, sys);
        /* (clang runs the #ifndef, which uses the macro, until it has learnt
           the guard: -Wunused-macros) */
        if (!p->unused_macros.empty() && !pp::include_guard_is_known(p, f))
            [[unlikely]]
            pp::unused_macro_used(p, fi->guard_macro);
        pp::skipped_include_show(p, from, path);
        return;
    }
    oi = -1;
    if (p->file_context_count)
        oi = pp::once_file_find(p, f);
    if (p->recording.on &&
        p->recording.once_mark_count < PP_HEADER_CACHE_ONCE_MARK_MAX &&
        (oi < 0 ||
         oi < static_cast<int>(p->recording.levels[p->recording.level_count - 1]
                                   .once_files_at_start))) [[unlikely]]
        p->recording.once_marks[p->recording.once_mark_count++] =
            VCC_LITERAL(pp::HeaderCacheOnceMark, f, oi >= 0);
    if (oi >= 0) {
        if (p->prefix) [[unlikely]]
            pp::prefix_reached(p, f, path, sys, sdir, true);
        if (p->options->deps)
            pp::dependency_add(p, path, sys);
        pp::skipped_include_show(p, from, path);
        return;
    }
    if (p->output_text_mode && f != p->builtin_file) [[unlikely]]
        pp::output_file_change(p, from, 1);
    const bool names_contained =
        p->contained.on && pp::contained_file_names(p, f, path, sdir, sys);
    if (f != p->builtin_file && from && !names_contained &&
        pp::header_cache_region_is_allowed(p)) {
        int d0 = p->context_depth;
        uint32_t b0 = p->next_location_base;
        unsigned c0 = p->counter_value;

        k = pp::header_cache_key_get(p->options_signature * 2 +
                                         (p->output_mode == 2),
                                     f, sdir, 0, path, sys, true);
        /* top-level: included from the main file or <built-in> (-include) */
        bool top =
            p->output_mode == 2 &&
            (p->file_context_count == 1 ||
             (p->file_context_count == 2 && from->lex_file == p->builtin_file));

        if (k && pp::header_cache_entry_serve(p, k)) {
            if (top) {
                pp::top_event_record(p, p->header_cache_last_entry, b0, c0, 0,
                                     1);
                if (p->context_depth > d0)
                    p->contexts[d0].top_level =
                        2; /* its end comes when the replay does */
                else
                    pp::top_event_record(p, p->header_cache_last_entry, 0, 0, 1,
                                         1);
            }
            return;
        }
        if (k && top) {
            pp::top_event_record(p, nullptr, b0, c0, 0, 0);
            p->top_region_recording = 1;
        }
    }
    c = pp::context_push(p);
    c->type = pp::PpContextFile;
    c->lexed_tokens = f->tok;
    c->count = f->ntok;
    c->source = f->src;
    c->lex_file = f;
    c->skeleton = fi;
    c->next_directive = 0;
    c->search_directory = sdir;
    c->spelled_path = path;
    {
        const char *sl = port::path_last_separator(path);

        if (sl) {
            c->spelled_directory_length = static_cast<uint32_t>(sl - path) + 1;
        } else {
            c->spelled_directory_length = 0;
        }
    }
    p->file_context_count++;
    if (p->options->show_includes && from && f != p->builtin_file &&
        from->lex_file != p->builtin_file) [[unlikely]]
        pp::include_show(p, path, false);
    pp::file_entry_add(p, c, f, path);
    if (p->prefix && from && f != p->builtin_file) [[unlikely]] {
        pp::prefix_entered(p, c);
        pp::prefix_reached(p, f, path, sys, sdir, false);
    }
    p->files[c->file_index].comment_position = f->src;
    p->files[c->file_index].comments_checked = 0;
    p->files[c->file_index].is_system = sys;
    p->files[c->file_index].guard_open =
        fi->guard_macro && !pp::macro_guard_is_defined(p, fi->guard_macro);
    if (p->markers_on && f != p->builtin_file) [[unlikely]]
        pp::line_marker_file_enter(p, &p->files[c->file_index]);
    if (from && from->lex_file != p->builtin_file && from->index) {
        p->files[c->file_index].included_from =
            from->location + from->lexed_tokens[from->index - 1].off;
    } else {
        p->files[c->file_index].included_from = 0;
    }
    if (fi->unbalanced) [[unlikely]] {
        /* clang's message at the directive; the file is not processed */
        const lex::Token *t = &f->tok[fi->unbalanced_token];

        if (fi->unbalanced == 2)
            diag::report_at(&p->diagnostics,
                            p->files[c->file_index].location_base + t->off,
                            "error", "unterminated conditional directive");
        else
            diag::report_at(
                &p->diagnostics, p->files[c->file_index].location_base + t->off,
                "error", "#%.*s without #if", (int)t->len, f->src + t->off);
        if (p->diagnostics.fatal_jump)
            longjmp(*p->diagnostics.fatal_jump, 1);
    }
    if (fresh) {
        int on = std::atomic_ref(pp::prefetch_enabled)
                     .load(std::memory_order_relaxed);

        if (on < 0) /* (threads race to set it: the same value) */
            std::atomic_ref(pp::prefetch_enabled)
                .store(on = !getenv("VXX_NOPREFETCH"),
                       std::memory_order_relaxed);
        if (on)
            pp::include_prefetch(p, c);
    }
    if (k)
        pp::header_cache_region_begin(p, k);
    if (names_contained) [[unlikely]]
        pp::contained_enter(p);
}

void module_text_enter(pp::Context *p, const char *path, const char *text,
                       size_t length)
{
    static_assert(static_cast<int>(lex::LexTokenFlagNoExpand) ==
                  static_cast<int>(pp::PpTokenFlagNoExpand));
    auto *f = static_cast<lex::File *>(
        common::region_alloc(&p->permanent_region, sizeof(lex::File)));

    memset(f, 0, sizeof(*f));
    const char *name = pp::string_copy(p, path, strlen(path));
    pp::text_file_lex(p, f, name, text, length);
    /* (the tokens are this context's own: text_file_lex made them) */
    auto *tokens = const_cast<lex::Token *>(f->tok);
    for (uint32_t i = 0; i < f->ntok; i++)
        if (tokens[i].kind == lex::LexTokenIdentifier)
            tokens[i].flags |= lex::LexTokenFlagNoExpand;
    /* (what it names came with it: a header that waits is not for it, and here
       would not see what the importer has included) */
    const bool contained = p->contained.on;
    p->contained.on = false;
    pp::file_enter(p, f, name, -1);
    p->contained.on = contained;
    p->files[p->contexts[p->context_depth - 1].file_index].module_file = true;
    p->contexts[p->context_depth - 1].barrier = 1;
}

void builtin_text_enter(pp::Context *p, const char *text, size_t length)
{
    pp::module_text_enter(p, "<builtins>", text, length);
    pp::FileEntry &file =
        p->files[p->contexts[p->context_depth - 1].file_index];
    file.is_system = 1;
    file.spelled_path = {}; /* (no dependency) */
    file.included_from = 0;
}

void module_text_leave(pp::Context *p)
{
    pp::PpContext *c = &p->contexts[p->context_depth - 1];

    if (c->type != pp::PpContextFile || !c->barrier)
        VBUG("no module's text to leave");
    if (p->diagnostics.pragma_transition_count) [[unlikely]]
        diag::pragma_file_end(&p->diagnostics,
                              p->files[c->file_index].included_from);
    p->file_context_count--;
    p->context_depth--;
}

void include_run(pp::Context *p, pp::PpContext *c, uint32_t b, uint32_t e,
                 int kind, uint32_t loc)
{
    char buf[4096];
    size_t n = 0;
    bool angled = false;
    int32_t sd = 0;
    const char *path = nullptr;
    const lex::File *f = nullptr;
    uint32_t floc = 0;
    int d = p->context_depth;
    pp::Ptok t{};
    const pp::IncludeAnswer *ie = nullptr;
    /* "x" or <x> as written: the name is the site's, so is the answer while the options and directory are */
    std::atomic<const pp::IncludeAnswer *> *site = nullptr;
    if (b < e &&
        (c->lexed_tokens[b].kind == lex::LexTokenString ||
         c->lexed_tokens[b].kind == lex::LexTokenLess) &&
        p->options_signature != PP_HEADER_CACHE_NONE) {
        site = &const_cast<pp::Skeleton *>(c->skeleton)
                    ->include_answers[c->next_directive - 1];
    } else {
        site = nullptr;
    }

    if (b < e &&
        (c->lexed_tokens[b].kind == lex::LexTokenString ||
         c->lexed_tokens[b].kind == lex::LexTokenLess)) { /* -Wextra-tokens */
        uint32_t i = b + 1;

        if (c->lexed_tokens[b].kind == lex::LexTokenLess)
            while (i < e && c->lexed_tokens[i - 1].kind != lex::LexTokenGreater)
                i++;
        if (i < e && c->lexed_tokens[i - 1].kind != lex::LexTokenLess)
            [[unlikely]]
            pp::directive_extra_token_warn(p, c, b - 1, i);
    }
    if (site &&
        (ie = std::atomic_load_explicit(site, std::memory_order_acquire))) {
        const char *fp = nullptr;
        size_t dl = 0;
        int32_t mode = pp::include_lookup_mode(
            p, c, c->lexed_tokens[b].kind == lex::LexTokenLess,
            kind == pp::PpDirectiveIncludeNext, &fp, &dl);

        if (ie->signature == p->options_signature && ie->mode == mode &&
            pp::include_answer_is_valid(p, ie) && dl < ie->key_length &&
            !pp::include_answer_key(ie)[dl] &&
            !memcmp(pp::include_answer_key(ie), fp, dl)) {
            pp::include_search_prefix_record(p, ie->used);
            if (p->recording.on && ie->used) [[unlikely]]
                pp::include_lookup_record(
                    p, c, pp::include_answer_key(ie) + dl + 1,
                    ie->key_length - dl - 1,
                    c->lexed_tokens[b].kind == lex::LexTokenLess,
                    kind == pp::PpDirectiveIncludeNext, ie->f,
                    ie->search_directory, ie->path);
            pp::file_enter(p, ie->f, ie->path, ie->search_directory);
            return;
        }
    }
    pp::context_directive_line_push(p, c, b, e);
    pp::token_raw_next(p, &t);
    floc = t.loc;
    if (t.kind == lex::LexTokenString || t.kind == lex::LexTokenLess ||
        t.kind == lex::LexTokenIdentifier) {
        bool ok = false;

        p->in_directive++;
        ok = pp::header_name_read(p, buf, sizeof(buf), &n, &angled, &t);
        p->in_directive--;
        if (!ok) {
            pp::context_pop_to(p, d);
            diag::report_at(&p->diagnostics, floc, "error",
                            "expected \"FILENAME\" or <FILENAME>");
            return;
        }
        if (!n) {
            pp::context_pop_to(p, d);
            diag::report_at(&p->diagnostics, floc, "error", "empty filename");
            return;
        }
    } else {
        if (t.kind != lex::LexTokenEof)
            loc = t.loc;
        pp::context_pop_to(p, d);
        diag::report_at(&p->diagnostics, loc, "error",
                        "expected \"FILENAME\" or <FILENAME>");
        return;
    }
    pp::context_pop_to(p, d);
    f = pp::include_find(p, c, buf, n, angled,
                         kind == pp::PpDirectiveIncludeNext, &sd, &path, &ie);
    if (!f && p->options->missing_taken) {
        pp::dependency_add(p, pp::string_copy(p, buf, n), false);
        return;
    }
    if (!f) {
        diag::Span r = {.b = floc, .e = floc + static_cast<uint32_t>(n) + 2};
        diag::Info di = {
            .what = "fatal error", .loc = floc, .r = common::vspan(&r, 1)};

        diag::report_extended(&p->diagnostics, &di, "'%.*s' file not found",
                              static_cast<int>(n), buf);
        if (p->diagnostics.fatal_jump && !p->options->fatal_continue)
            longjmp(*p->diagnostics.fatal_jump, 1);
        return;
    }
    if (site && ie)
        std::atomic_store_explicit(site, ie, std::memory_order_release);
    /* (its path begins as one beside the file does) */
    if (p->prefix && port::path_is_absolute(buf)) [[unlikely]]
        pp::prefix_path_read(p, floc);
    pp::file_enter(p, f, path, sd);
}

} // namespace pp

} // extern "C++"
