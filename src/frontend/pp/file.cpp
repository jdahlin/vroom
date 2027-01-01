/* vcc preprocessor: process-wide allocation, the per-file token skeleton, arenas */
module;

#include <atomic>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/bytes.h"
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* ---------------- shared (process-wide) allocation ---------------- */

static char *shared_region_base;
std::atomic<size_t> shared_region_used;
#define PP_SHARED_REGION_SIZE                                                  \
    (1ull                                                                      \
     << 34) /* address space; the header cache stops storing at pp_header_cache_memory_limit (8 GB) */

void *shared_allocate(size_t n)
{
    char *b0 =
        std::atomic_ref(pp::shared_region_base).load(std::memory_order_acquire);
    size_t off = 0;

    if (!b0) [[unlikely]] {
        char *b = static_cast<char *>(
                 pp::address_space_reserve(PP_SHARED_REGION_SIZE)),
             *z = nullptr;

        if (std::atomic_ref(pp::shared_region_base)
                .compare_exchange_strong(z, b, std::memory_order_acq_rel,
                                         std::memory_order_acquire))
            b0 = b;
        else
            port::memory_unmap(b, PP_SHARED_REGION_SIZE),
                b0 = z; /* the winner's; never re-read the base plainly */
    }
    off = std::atomic_fetch_add(&pp::shared_region_used,
                                (n + 15) & ~static_cast<size_t>(15));
    if (off + n > PP_SHARED_REGION_SIZE)
        common::job_fail_table_full(
            "preprocessor memory full (16 GB shared region)");
    return b0 + off;
}

size_t memory_kept()
{
    return std::atomic_load(&pp::shared_region_used) + lex::memory_kept();
}

const char *shared_base()
{
    return std::atomic_ref(pp::shared_region_base)
        .load(std::memory_order_acquire);
}

bool token_spelling_equals(const lex::File *f, const lex::Token *v,
                           const char *s)
{
    size_t n = strlen(s);

    return v->len == n && !memcmp(f->src + v->off, s, n);
}

static uint32_t directive_kind_find(const lex::File *f, uint32_t i,
                                    uint32_t end)
{
    const lex::Token *v = &f->tok[i];

    if (i >= end)
        return pp::PpDirectiveNull;
    if (v->kind == lex::LexTokenNumber)
        return pp::PpDirectiveLineMarker;
    if (v->kind != lex::LexTokenIdentifier)
        return pp::PpDirectiveOther;
    switch (v->id) {
    case cc::KW_if:
        return pp::PpDirectiveIf;
    case cc::KW_ifdef:
        return pp::PpDirectiveIfdef;
    case cc::KW_ifndef:
        return pp::PpDirectiveIfndef;
    case cc::KW_elif:
        return pp::PpDirectiveElif;
    case cc::KW_elifdef:
        return pp::PpDirectiveElifdef;
    case cc::KW_elifndef:
        return pp::PpDirectiveElifndef;
    case cc::KW_else:
        return pp::PpDirectiveElse;
    case cc::KW_endif:
        return pp::PpDirectiveEndif;
    case cc::KW_define:
        return pp::PpDirectiveDefine;
    case cc::KW_undef:
        return pp::PpDirectiveUndef;
    case cc::KW_include:
        return pp::PpDirectiveInclude;
    case cc::KW_include_next:
        return pp::PpDirectiveIncludeNext;
    case cc::KW_pragma:
        return pp::PpDirectivePragma;
    case cc::KW_error:
        return pp::PpDirectiveError;
    case cc::KW_warning:
        return pp::PpDirectiveWarning;
    case cc::KW_line:
        return pp::PpDirectiveLine;
    }
    if (pp::token_spelling_equals(f, v, "import"))
        return pp::PpDirectiveImport;
    if (pp::token_spelling_equals(f, v, "embed"))
        return pp::PpDirectiveEmbed;
    if (pp::token_spelling_equals(f, v, "ident") ||
        pp::token_spelling_equals(f, v, "sccs"))
        return pp::PpDirectiveIdent;
    if (pp::token_spelling_equals(f, v, "__include_macros"))
        return pp::PpDirectiveImacros; /* -imacros, from <built-in> only */
    return pp::PpDirectiveOther;
}

/* Kind and flags occupy adjacent bytes. Check both with one unaligned
 * word load while scanning every token for preprocessing directives. */
static inline bool token_starts_directive(const lex::Token *t)
{
    static_assert(offsetof(lex::Token, flags) == offsetof(lex::Token, kind) + 1,
                  "token header layout");
    uint16_t tag = 0;
    memcpy(&tag,
           common::object_at<const unsigned char>(t) +
               offsetof(lex::Token, kind),
           sizeof tag);
    if constexpr (std::endian::native == std::endian::big)
        tag = std::byteswap(tag);
    return (tag & (0xffu | (lex::LexTokenFlagLineStart << 8))) ==
           (lex::LexTokenHash | (lex::LexTokenFlagLineStart << 8));
}

static pp::Skeleton *skeleton_build(const lex::File *f)
{
    const lex::Token *t = f->tok;
    uint32_t n = f->ntok, sp = 0, *stk = nullptr;
    auto *fi =
        static_cast<pp::Skeleton *>(pp::shared_allocate(sizeof(pp::Skeleton)));
    pp::DirectiveSpan *d = nullptr;

    /* Keep just the directive positions. The second pass only needs
	 * these tokens and their lines, even in a large amalgamation. */
    common::vector<uint32_t> positions;
    for (uint32_t i = 0; i < n; i++)
        if (pp::token_starts_directive(&t[i]))
            positions.push_back(i);
    uint32_t count = positions.size();
    d = static_cast<pp::DirectiveSpan *>(
        pp::shared_allocate((static_cast<size_t>(count) + 1) * sizeof(*d)));
    stk = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(count) + 1) * sizeof(*stk)));
    for (uint32_t nd = 0; nd < count; nd++) {
        uint32_t i = positions[nd], e = 0, k = 0;

        for (e = i + 1; e < n && !(t[e].flags & lex::LexTokenFlagLineStart);
             e++)
            ;
        k = pp::directive_kind_find(f, i + 1, e);
        d[nd] = VCC_LITERAL(pp::DirectiveSpan, i, e, 0, k);
        switch (k) {
        case pp::PpDirectiveIf:
        case pp::PpDirectiveIfdef:
        case pp::PpDirectiveIfndef:
            stk[sp++] = nd;
            break;
        case pp::PpDirectiveElif:
        case pp::PpDirectiveElifdef:
        case pp::PpDirectiveElifndef:
        case pp::PpDirectiveElse:
            if (!sp) {
                if (!fi->unbalanced)
                    fi->unbalanced = 1, fi->unbalanced_token = i + 1;
                break;
            }
            d[stk[sp - 1]].next_in_group = nd;
            stk[sp - 1] = nd;
            break;
        case pp::PpDirectiveEndif:
            if (!sp) {
                if (!fi->unbalanced)
                    fi->unbalanced = 1, fi->unbalanced_token = i + 1;
                break;
            }
            d[stk[--sp]].next_in_group = nd;
            break;
        }
    }
    if (sp && !fi->unbalanced)
        fi->unbalanced = 2,
        fi->unbalanced_token = d[stk[sp - 1]].hash_token + 1;
    free(stk);
    positions.release();
    fi->directives = d;
    fi->macros = static_cast<std::atomic<const pp::Macro *> *>(
        pp::shared_allocate((static_cast<size_t>(count) + 1) *
                            sizeof(*fi->macros))); /* fresh: zero */
    fi->include_answers = static_cast<std::atomic<const pp::IncludeAnswer *> *>(
        pp::shared_allocate((static_cast<size_t>(count) + 1) *
                            sizeof(*fi->include_answers)));
    fi->directive_count = count;
    /*
	 * Include guard: the file is one #ifndef X / #if !defined(X) group
	 * (no #else/#elif) with nothing before or after it.
	 */
    if (!fi->unbalanced && count >= 2 && d[0].hash_token == 0) {
        uint32_t g = 0, e = d[0].end_token;

        if (d[0].kind == pp::PpDirectiveIfndef && e == 3 &&
            t[2].kind == lex::LexTokenIdentifier)
            g = t[2].id;
        else if (d[0].kind == pp::PpDirectiveIf &&
                 t[2].kind == lex::LexTokenExclamation &&
                 t[3].kind == lex::LexTokenIdentifier &&
                 t[3].id == cc::KW_defined) {
            if (e == 5 && t[4].kind == lex::LexTokenIdentifier)
                g = t[4].id;
            else if (e == 7 && t[4].kind == lex::LexTokenLeftParen &&
                     t[5].kind == lex::LexTokenIdentifier &&
                     t[6].kind == lex::LexTokenRightParen)
                g = t[5].id;
        }
        if (g) {
            uint32_t k = d[0].next_in_group;

            if (d[k].kind == pp::PpDirectiveEndif && d[k].end_token == n)
                fi->guard_macro = g;
        }
    }
    return fi;
}

/* *fresh: built by this call (the file's first entry in the process) */
const pp::Skeleton *skeleton_get(const lex::File *f, bool *fresh)
{
    auto *w = const_cast<lex::File *>(f);
    void *fi = std::atomic_ref(w->pp).load(std::memory_order_acquire),
         *z = nullptr;

    *fresh = false;
    if (fi != nullptr) [[likely]]
        return static_cast<const pp::Skeleton *>(fi);
    fi = pp::skeleton_build(f);
    if (!std::atomic_ref(w->pp).compare_exchange_strong(
            z, fi, std::memory_order_acq_rel, std::memory_order_acquire))
        return static_cast<const pp::Skeleton *>(
            z); /* lost the race; ours is wasted */
    *fresh = true;
    return static_cast<const pp::Skeleton *>(fi);
}

/* 1-based line of byte offset off */
uint32_t file_line_of_offset(const lex::File *f, const pp::Skeleton *cfi,
                             uint32_t off)
{
    auto *fi = const_cast<pp::Skeleton *>(cfi);
    uint32_t *l = std::atomic_ref(fi->line_offsets)
                      .load(std::memory_order_acquire),
             n = 0, lo = 0, hi = 0;

    if (!l) {
        uint32_t *z = nullptr, c = 0;

        lex::file_bytes_need(f);
        const char *end = f->src + f->size;
        for (const char *p = f->src;
             (p = static_cast<const char *>(
                  memchr(p, '\n', static_cast<size_t>(end - p))));
             p++)
            c++;
        l = static_cast<uint32_t *>(
            pp::shared_allocate((static_cast<size_t>(c) + 1) * sizeof(*l)));
        c = 0;
        for (const char *p = f->src;
             (p = static_cast<const char *>(
                  memchr(p, '\n', static_cast<size_t>(end - p))));
             p++)
            l[c++] = static_cast<uint32_t>(p - f->src);
        std::atomic_ref(fi->line_count)
            .store(c, std::memory_order_relaxed); /* a loser writes it too */
        if (!std::atomic_ref(fi->line_offsets)
                 .compare_exchange_strong(z, l, std::memory_order_acq_rel,
                                          std::memory_order_acquire))
            l = z;
    }
    n = std::atomic_ref(fi->line_count).load(std::memory_order_acquire);
    /* number of newlines before off */
    lo = 0, hi = n;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;

        if (l[mid] < off)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo + 1;
}

uint32_t file_line_start_of_offset(const lex::File *f, const pp::Skeleton *cfi,
                                   uint32_t off)
{
    uint32_t line = pp::file_line_of_offset(f, cfi, off);
    if (line == 1)
        return 0;
    return std::atomic_ref(const_cast<pp::Skeleton *>(cfi)->line_offsets)
               .load(std::memory_order_acquire)[line - 2] +
           1;
}

void line_tables_complete(const pp::Context *p)
{
    for (uint32_t i = 0; i < p->file_count; i++)
        if (p->files[i].lex_file && p->files[i].skeleton)
            pp::file_line_of_offset(p->files[i].lex_file, p->files[i].skeleton,
                                    0);
}

void file_text_need(const pp::FileEntry *e)
{
    const uint32_t *ends = nullptr;
    uint32_t count = 0;
    if (e->skeleton) {
        auto *skeleton = const_cast<pp::Skeleton *>(e->skeleton);
        ends = std::atomic_ref(skeleton->line_offsets)
                   .load(std::memory_order_acquire);
        if (ends)
            count = std::atomic_ref(skeleton->line_count)
                        .load(std::memory_order_acquire);
    }
    lex::file_bytes_need(e->lex_file, ends, count);
}

} // namespace pp

} // extern "C++"
