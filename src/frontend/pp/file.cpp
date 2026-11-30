/* vcc preprocessor: process-wide allocation, the per-file token skeleton, arenas */
#include "common/attributes.h"
#include "common/literal.h"
#include "pp-internal.h"
#include "common/vector.h"

/* ---------------- shared (process-wide) allocation ---------------- */

static char *pp_shared_region_base;
_Atomic size_t pp_shared_region_used;
#define PP_SHARED_REGION_SIZE                                                  \
    (1ull                                                                      \
     << 34) /* address space; the header cache stops storing at pp_header_cache_memory_limit (8 GB) */

VPRIV void *pp_shared_allocate(size_t n)
{
    char *b0 = __atomic_load_n(&pp_shared_region_base, __ATOMIC_ACQUIRE);
    size_t off;

    if (unlikely(!b0)) {
        char *b = static_cast<char *>(
                 pp_address_space_reserve(PP_SHARED_REGION_SIZE)),
             *z = nullptr;

        if (__atomic_compare_exchange_n(&pp_shared_region_base, &z, b, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            b0 = b;
        else
            munmap(b, PP_SHARED_REGION_SIZE),
                b0 = z; /* the winner's; never re-read the base plainly */
    }
    off = atomic_fetch_add(&pp_shared_region_used, (n + 15) & ~(size_t)15);
    if (off + n > PP_SHARED_REGION_SIZE)
        vjob_fail_table_full("preprocessor memory full (16 GB shared region)");
    return b0 + off;
}

VPRIV const char *pp_shared_base(void)
{
    return __atomic_load_n(&pp_shared_region_base, __ATOMIC_ACQUIRE);
}

static int pp_token_spelling_equals(const lex::File *f, const lex::Token *v,
                                    const char *s)
{
    size_t n = strlen(s);

    return v->len == n && !memcmp(f->src + v->off, s, n);
}

static uint32_t pp_directive_kind_find(const lex::File *f, uint32_t i,
                                       uint32_t end)
{
    const lex::Token *v = &f->tok[i];

    if (i >= end)
        return PP_DIRECTIVE_NULL;
    if (v->kind == lex::LEX_TOKEN_NUMBER)
        return PP_DIRECTIVE_LINE_MARKER;
    if (v->kind != lex::LEX_TOKEN_IDENTIFIER)
        return PP_DIRECTIVE_OTHER;
    switch (v->id) {
    case KW_if:
        return PP_DIRECTIVE_IF;
    case KW_ifdef:
        return PP_DIRECTIVE_IFDEF;
    case KW_ifndef:
        return PP_DIRECTIVE_IFNDEF;
    case KW_elif:
        return PP_DIRECTIVE_ELIF;
    case KW_elifdef:
        return PP_DIRECTIVE_ELIFDEF;
    case KW_elifndef:
        return PP_DIRECTIVE_ELIFNDEF;
    case KW_else:
        return PP_DIRECTIVE_ELSE;
    case KW_endif:
        return PP_DIRECTIVE_ENDIF;
    case KW_define:
        return PP_DIRECTIVE_DEFINE;
    case KW_undef:
        return PP_DIRECTIVE_UNDEF;
    case KW_include:
        return PP_DIRECTIVE_INCLUDE;
    case KW_include_next:
        return PP_DIRECTIVE_INCLUDE_NEXT;
    case KW_pragma:
        return PP_DIRECTIVE_PRAGMA;
    case KW_error:
        return PP_DIRECTIVE_ERROR;
    case KW_warning:
        return PP_DIRECTIVE_WARNING;
    case KW_line:
        return PP_DIRECTIVE_LINE;
    }
    if (pp_token_spelling_equals(f, v, "import"))
        return PP_DIRECTIVE_IMPORT;
    if (pp_token_spelling_equals(f, v, "embed"))
        return PP_DIRECTIVE_EMBED;
    if (pp_token_spelling_equals(f, v, "ident") ||
        pp_token_spelling_equals(f, v, "sccs"))
        return PP_DIRECTIVE_IDENT;
    if (pp_token_spelling_equals(f, v, "__include_macros"))
        return PP_DIRECTIVE_IMACROS; /* -imacros, from <built-in> only */
    return PP_DIRECTIVE_OTHER;
}

/* Kind and flags occupy adjacent bytes. Check both with one unaligned
 * word load while scanning every token for preprocessing directives. */
static inline bool pp_token_starts_directive(const lex::Token *t)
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
    tag = __builtin_bswap16(tag);
#endif
    return (tag & (0xffu | (lex::LEX_TOKEN_FLAG_LINE_START << 8))) ==
           (lex::LEX_TOKEN_HASH | (lex::LEX_TOKEN_FLAG_LINE_START << 8));
}

static pp_skeleton *pp_skeleton_build(const lex::File *f)
{
    const lex::Token *t = f->tok;
    uint32_t n = f->ntok, count = 0, sp = 0, *stk;
    pp_skeleton *fi =
        static_cast<pp_skeleton *>(pp_shared_allocate(sizeof(*fi)));
    pp_directive_span *d;

    /* Keep just the directive positions. The second pass only needs
	 * these tokens and their lines, even in a large amalgamation. */
    uint32_t *positions = nullptr;
    size_t capacity = 0;
    for (uint32_t i = 0; i < n; i++)
        if (pp_token_starts_directive(&t[i]))
            VVECTOR_APPEND(positions, count, capacity, i);
    d = static_cast<pp_directive_span *>(
        pp_shared_allocate((static_cast<size_t>(count) + 1) * sizeof(*d)));
    stk = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(count) + 1) * sizeof(*stk)));
    for (uint32_t nd = 0; nd < count; nd++) {
        uint32_t i = positions[nd], e, k;

        for (e = i + 1; e < n && !(t[e].flags & lex::LEX_TOKEN_FLAG_LINE_START);
             e++)
            ;
        k = pp_directive_kind_find(f, i + 1, e);
        d[nd] = VCC_LITERAL(pp_directive_span, i, e, 0, k);
        switch (k) {
        case PP_DIRECTIVE_IF:
        case PP_DIRECTIVE_IFDEF:
        case PP_DIRECTIVE_IFNDEF:
            stk[sp++] = nd;
            break;
        case PP_DIRECTIVE_ELIF:
        case PP_DIRECTIVE_ELIFDEF:
        case PP_DIRECTIVE_ELIFNDEF:
        case PP_DIRECTIVE_ELSE:
            if (!sp) {
                if (!fi->unbalanced)
                    fi->unbalanced = 1, fi->unbalanced_token = i + 1;
                break;
            }
            d[stk[sp - 1]].next_in_group = nd;
            stk[sp - 1] = nd;
            break;
        case PP_DIRECTIVE_ENDIF:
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
    fi->macros = static_cast<_Atomic(const pp_macro *) *>(
        pp_shared_allocate((static_cast<size_t>(count) + 1) *
                           sizeof(*fi->macros))); /* fresh: zero */
    fi->include_answers =
        static_cast<_Atomic(const pp_include_answer *) *>(pp_shared_allocate(
            (static_cast<size_t>(count) + 1) * sizeof(*fi->include_answers)));
    fi->directive_count = count;
    /*
	 * Include guard: the file is one #ifndef X / #if !defined(X) group
	 * (no #else/#elif) with nothing before or after it.
	 */
    if (!fi->unbalanced && count >= 2 && d[0].hash_token == 0) {
        uint32_t g = 0, e = d[0].end_token;

        if (d[0].kind == PP_DIRECTIVE_IFNDEF && e == 3 &&
            t[2].kind == lex::LEX_TOKEN_IDENTIFIER)
            g = t[2].id;
        else if (d[0].kind == PP_DIRECTIVE_IF &&
                 t[2].kind == lex::LEX_TOKEN_EXCLAMATION &&
                 t[3].kind == lex::LEX_TOKEN_IDENTIFIER &&
                 t[3].id == KW_defined) {
            if (e == 5 && t[4].kind == lex::LEX_TOKEN_IDENTIFIER)
                g = t[4].id;
            else if (e == 7 && t[4].kind == lex::LEX_TOKEN_LEFT_PAREN &&
                     t[5].kind == lex::LEX_TOKEN_IDENTIFIER &&
                     t[6].kind == lex::LEX_TOKEN_RIGHT_PAREN)
                g = t[5].id;
        }
        if (g) {
            uint32_t k = d[0].next_in_group;

            if (d[k].kind == PP_DIRECTIVE_ENDIF && d[k].end_token == n)
                fi->guard_macro = g;
        }
    }
    return fi;
}

/* *fresh: built by this call (the file's first entry in the process) */
VPRIV const pp_skeleton *pp_skeleton_get(const lex::File *f, bool *fresh)
{
    lex::File *w = VUNCONST(lex::File *, f);
    void *fi = __atomic_load_n(&w->pp, __ATOMIC_ACQUIRE), *z = nullptr;

    *fresh = false;
    if (likely(fi != nullptr))
        return static_cast<const pp_skeleton *>(fi);
    fi = pp_skeleton_build(f);
    if (!__atomic_compare_exchange_n(&w->pp, &z, fi, 0, __ATOMIC_ACQ_REL,
                                     __ATOMIC_ACQUIRE))
        return static_cast<const pp_skeleton *>(
            z); /* lost the race; ours is wasted */
    *fresh = true;
    return static_cast<const pp_skeleton *>(fi);
}

/* 1-based line of byte offset off */
VPRIV uint32_t pp_file_line_of_offset(const lex::File *f,
                                      const pp_skeleton *cfi, uint32_t off)
{
    pp_skeleton *fi = VUNCONST(pp_skeleton *, cfi);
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
            pp_shared_allocate((static_cast<size_t>(c) + 1) * sizeof(*l)));
        c = 0;
        for (const char *p = f->src;
             (p = static_cast<const char *>(
                  memchr(p, '\n', static_cast<size_t>(end - p))));
             p++)
            l[c++] = static_cast<uint32_t>(p - f->src);
        __atomic_store_n(&fi->line_count, c,
                         __ATOMIC_RELAXED); /* a loser writes it too */
        if (!__atomic_compare_exchange_n(&fi->line_offsets, &z, l, 0,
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
