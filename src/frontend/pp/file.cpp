/* vcc preprocessor: process-wide allocation, the per-file token skeleton, arenas */
#include <bit>
#include "common/attributes.h"
#include "common/literal.h"
#include "pp-internal.h"
#include "common/vector.h"

namespace pp
{

/* ---------------- shared (process-wide) allocation ---------------- */

static char *shared_region_base;
std::atomic<size_t> shared_region_used;
#define PP_SHARED_REGION_SIZE                                                  \
    (1ull                                                                      \
     << 34) /* address space; the header cache stops storing at pp_header_cache_memory_limit (8 GB) */

VPRIV void *shared_allocate(size_t n)
{
    char *b0 = __atomic_load_n(&pp::shared_region_base, __ATOMIC_ACQUIRE);
    size_t off;

    if (!b0) [[unlikely]] {
        char *b = static_cast<char *>(
                 pp::address_space_reserve(PP_SHARED_REGION_SIZE)),
             *z = nullptr;

        if (__atomic_compare_exchange_n(&pp::shared_region_base, &z, b, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            b0 = b;
        else
            munmap(b, PP_SHARED_REGION_SIZE),
                b0 = z; /* the winner's; never re-read the base plainly */
    }
    off = std::atomic_fetch_add(&pp::shared_region_used,
                                (n + 15) & ~static_cast<size_t>(15));
    if (off + n > PP_SHARED_REGION_SIZE)
        common::job_fail_table_full(
            "preprocessor memory full (16 GB shared region)");
    return b0 + off;
}

VPRIV const char *shared_base()
{
    return __atomic_load_n(&pp::shared_region_base, __ATOMIC_ACQUIRE);
}

static int token_spelling_equals(const lex::File *f, const lex::Token *v,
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
        return pp::PP_DIRECTIVE_NULL;
    if (v->kind == lex::LEX_TOKEN_NUMBER)
        return pp::PP_DIRECTIVE_LINE_MARKER;
    if (v->kind != lex::LEX_TOKEN_IDENTIFIER)
        return pp::PP_DIRECTIVE_OTHER;
    switch (v->id) {
    case cc::KW_if:
        return pp::PP_DIRECTIVE_IF;
    case cc::KW_ifdef:
        return pp::PP_DIRECTIVE_IFDEF;
    case cc::KW_ifndef:
        return pp::PP_DIRECTIVE_IFNDEF;
    case cc::KW_elif:
        return pp::PP_DIRECTIVE_ELIF;
    case cc::KW_elifdef:
        return pp::PP_DIRECTIVE_ELIFDEF;
    case cc::KW_elifndef:
        return pp::PP_DIRECTIVE_ELIFNDEF;
    case cc::KW_else:
        return pp::PP_DIRECTIVE_ELSE;
    case cc::KW_endif:
        return pp::PP_DIRECTIVE_ENDIF;
    case cc::KW_define:
        return pp::PP_DIRECTIVE_DEFINE;
    case cc::KW_undef:
        return pp::PP_DIRECTIVE_UNDEF;
    case cc::KW_include:
        return pp::PP_DIRECTIVE_INCLUDE;
    case cc::KW_include_next:
        return pp::PP_DIRECTIVE_INCLUDE_NEXT;
    case cc::KW_pragma:
        return pp::PP_DIRECTIVE_PRAGMA;
    case cc::KW_error:
        return pp::PP_DIRECTIVE_ERROR;
    case cc::KW_warning:
        return pp::PP_DIRECTIVE_WARNING;
    case cc::KW_line:
        return pp::PP_DIRECTIVE_LINE;
    }
    if (pp::token_spelling_equals(f, v, "import"))
        return pp::PP_DIRECTIVE_IMPORT;
    if (pp::token_spelling_equals(f, v, "embed"))
        return pp::PP_DIRECTIVE_EMBED;
    if (pp::token_spelling_equals(f, v, "ident") ||
        pp::token_spelling_equals(f, v, "sccs"))
        return pp::PP_DIRECTIVE_IDENT;
    if (pp::token_spelling_equals(f, v, "__include_macros"))
        return pp::PP_DIRECTIVE_IMACROS; /* -imacros, from <built-in> only */
    return pp::PP_DIRECTIVE_OTHER;
}

/* Kind and flags occupy adjacent bytes. Check both with one unaligned
 * word load while scanning every token for preprocessing directives. */
static inline bool token_starts_directive(const lex::Token *t)
{
    _Static_assert(offsetof(lex::Token, flags) ==
                       offsetof(lex::Token, kind) + 1,
                   "token header layout");
    uint16_t tag;
    memcpy(&tag,
           reinterpret_cast<const unsigned char *>(t) +
               offsetof(lex::Token, kind),
           sizeof tag);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    tag = std::byteswap(tag);
#endif
    return (tag & (0xffu | (lex::LEX_TOKEN_FLAG_LINE_START << 8))) ==
           (lex::LEX_TOKEN_HASH | (lex::LEX_TOKEN_FLAG_LINE_START << 8));
}

static pp::Skeleton *skeleton_build(const lex::File *f)
{
    const lex::Token *t = f->tok;
    uint32_t n = f->ntok, count = 0, sp = 0, *stk;
    auto *fi =
        static_cast<pp::Skeleton *>(pp::shared_allocate(sizeof(pp::Skeleton)));
    pp::DirectiveSpan *d;

    /* Keep just the directive positions. The second pass only needs
	 * these tokens and their lines, even in a large amalgamation. */
    uint32_t *positions = nullptr;
    size_t capacity = 0;
    for (uint32_t i = 0; i < n; i++)
        if (pp::token_starts_directive(&t[i]))
            VVECTOR_APPEND(positions, count, capacity, i);
    d = static_cast<pp::DirectiveSpan *>(
        pp::shared_allocate((static_cast<size_t>(count) + 1) * sizeof(*d)));
    stk = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(count) + 1) * sizeof(*stk)));
    for (uint32_t nd = 0; nd < count; nd++) {
        uint32_t i = positions[nd], e, k;

        for (e = i + 1; e < n && !(t[e].flags & lex::LEX_TOKEN_FLAG_LINE_START);
             e++)
            ;
        k = pp::directive_kind_find(f, i + 1, e);
        d[nd] = VCC_LITERAL(pp::DirectiveSpan, i, e, 0, k);
        switch (k) {
        case pp::PP_DIRECTIVE_IF:
        case pp::PP_DIRECTIVE_IFDEF:
        case pp::PP_DIRECTIVE_IFNDEF:
            stk[sp++] = nd;
            break;
        case pp::PP_DIRECTIVE_ELIF:
        case pp::PP_DIRECTIVE_ELIFDEF:
        case pp::PP_DIRECTIVE_ELIFNDEF:
        case pp::PP_DIRECTIVE_ELSE:
            if (!sp) {
                if (!fi->unbalanced)
                    fi->unbalanced = 1, fi->unbalanced_token = i + 1;
                break;
            }
            d[stk[sp - 1]].next_in_group = nd;
            stk[sp - 1] = nd;
            break;
        case pp::PP_DIRECTIVE_ENDIF:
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
    free(positions);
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

        if (d[0].kind == pp::PP_DIRECTIVE_IFNDEF && e == 3 &&
            t[2].kind == lex::LEX_TOKEN_IDENTIFIER)
            g = t[2].id;
        else if (d[0].kind == pp::PP_DIRECTIVE_IF &&
                 t[2].kind == lex::LEX_TOKEN_EXCLAMATION &&
                 t[3].kind == lex::LEX_TOKEN_IDENTIFIER &&
                 t[3].id == cc::KW_defined) {
            if (e == 5 && t[4].kind == lex::LEX_TOKEN_IDENTIFIER)
                g = t[4].id;
            else if (e == 7 && t[4].kind == lex::LEX_TOKEN_LEFT_PAREN &&
                     t[5].kind == lex::LEX_TOKEN_IDENTIFIER &&
                     t[6].kind == lex::LEX_TOKEN_RIGHT_PAREN)
                g = t[5].id;
        }
        if (g) {
            uint32_t k = d[0].next_in_group;

            if (d[k].kind == pp::PP_DIRECTIVE_ENDIF && d[k].end_token == n)
                fi->guard_macro = g;
        }
    }
    return fi;
}

/* *fresh: built by this call (the file's first entry in the process) */
VPRIV const pp::Skeleton *skeleton_get(const lex::File *f, bool *fresh)
{
    lex::File *w = VUNCONST(lex::File *, f);
    void *fi = __atomic_load_n(&w->pp, __ATOMIC_ACQUIRE), *z = nullptr;

    *fresh = false;
    if (fi != nullptr) [[likely]]
        return static_cast<const pp::Skeleton *>(fi);
    fi = pp::skeleton_build(f);
    if (!__atomic_compare_exchange_n(&w->pp, &z, fi, false, __ATOMIC_ACQ_REL,
                                     __ATOMIC_ACQUIRE))
        return static_cast<const pp::Skeleton *>(
            z); /* lost the race; ours is wasted */
    *fresh = true;
    return static_cast<const pp::Skeleton *>(fi);
}

/* 1-based line of byte offset off */
VPRIV uint32_t file_line_of_offset(const lex::File *f, const pp::Skeleton *cfi,
                                   uint32_t off)
{
    pp::Skeleton *fi = VUNCONST(pp::Skeleton *, cfi);
    uint32_t *l = __atomic_load_n(&fi->line_offsets, __ATOMIC_ACQUIRE), n, lo,
             hi;

    if (!l) {
        uint32_t *z = nullptr, c = 0;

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
        __atomic_store_n(&fi->line_count, c,
                         __ATOMIC_RELAXED); /* a loser writes it too */
        if (!__atomic_compare_exchange_n(&fi->line_offsets, &z, l, false,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            l = z;
    }
    n = __atomic_load_n(&fi->line_count, __ATOMIC_ACQUIRE);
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

} // namespace pp
