/* vcc front end: attribute tables, parsing, merging, typo correction and asm labels */
#include <array>
#include "cc-internal.h"
#include "frontend/c/ast-builder.h"

namespace cc
{

/* ---------------- attributes ---------------- */

enum {
    CC_ATTRIBUTE_NONE,
    CC_ATTRIBUTE_INTERRUPT,
    CC_ATTRIBUTE_MS_STRUCT,
    CC_ATTRIBUTE_ALIGNED,
    CC_ATTRIBUTE_PACKED,
    CC_ATTRIBUTE_SECTION,
    CC_ATTRIBUTE_MODE,
    CC_ATTRIBUTE_CLEANUP,
    CC_ATTRIBUTE_VCC_CATCH,
    CC_ATTRIBUTE_ALIAS,
    CC_ATTRIBUTE_WEAK,
    CC_ATTRIBUTE_USED,
    CC_ATTRIBUTE_UNUSED,
    CC_ATTRIBUTE_NORETURN,
    CC_ATTRIBUTE_ALWAYS_INLINE,
    CC_ATTRIBUTE_NOINLINE,
    CC_ATTRIBUTE_GNU_INLINE,
    CC_ATTRIBUTE_TRANSPARENT_UNION,
    CC_ATTRIBUTE_VISIBILITY,
    CC_ATTRIBUTE_CONSTRUCTOR,
    CC_ATTRIBUTE_DESTRUCTOR,
    CC_ATTRIBUTE_COUNTED_BY,
    CC_ATTRIBUTE_VECTOR_SIZE,
    CC_ATTRIBUTE_COLD,
    CC_ATTRIBUTE_NONSTRING,
    CC_ATTRIBUTE_MAY_ALIAS,
    CC_ATTRIBUTE_WEAKREF,
    CC_ATTRIBUTE_NAKED,
    CC_ATTRIBUTE_NOCF,
    CC_ATTRIBUTE_ERROR,
    CC_ATTRIBUTE_OVERLOADABLE,
    CC_ATTRIBUTE_NOINSTR,
    CC_ATTRIBUTE_TLS_MODEL,
    CC_ATTRIBUTE_EXT_VECTOR,
    CC_ATTRIBUTE_DEPRECATED,
    CC_ATTRIBUTE_WUR,
    CC_ATTRIBUTE_NODISCARD,
    CC_ATTRIBUTE_IFUNC,
    CC_ATTRIBUTE_NONNULL,
    CC_ATTRIBUTE_FORMAT,
    CC_ATTRIBUTE_FORMAT_ARG,
    CC_ATTRIBUTE_PURE,
    CC_ATTRIBUTE_CONST,
    CC_ATTRIBUTE_UNAVAILABLE,
    CC_ATTRIBUTE_TARGET,
    CC_ATTRIBUTE_RETURNS_TWICE,
    CC_ATTRIBUTE_DISABLE_TAIL_CALLS,
    CC_ATTRIBUTE_NOT_TAIL_CALLED,
    CC_ATTRIBUTE_OPTNONE,
    CC_ATTRIBUTE_PRESERVE_MOST,
    CC_ATTRIBUTE_PRESERVE_ALL,
    CC_ATTRIBUTE_PRESERVE_NONE,
    /* from here on only where clang knows them for the target (cc_attribute_is_known): else "unknown attribute" */
    CC_ATTRIBUTE_GCC_STRUCT,
    CC_ATTRIBUTE_MS_ABI,
    CC_ATTRIBUTE_SYSV_ABI,
    CC_ATTRIBUTE_DLLIMPORT,
    CC_ATTRIBUTE_DLLEXPORT,
    CC_ATTRIBUTE_CDECL,
    CC_ATTRIBUTE_STDCALL,
    CC_ATTRIBUTE_FASTCALL,
    CC_ATTRIBUTE_THISCALL,
    CC_ATTRIBUTE_VECTORCALL,
    CC_ATTRIBUTE_PASCAL,
    CC_ATTRIBUTE_REGCALL,
    CC_ATTRIBUTE_MUSTTAIL,
    CC_ATTRIBUTE_COUNT
};

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static const char *const attribute_names[cc::CC_ATTRIBUTE_COUNT] = {
    [cc::CC_ATTRIBUTE_INTERRUPT] = "interrupt",
    [cc::CC_ATTRIBUTE_MS_STRUCT] = "ms_struct",
    [cc::CC_ATTRIBUTE_ALIGNED] = "aligned",
    [cc::CC_ATTRIBUTE_PACKED] = "packed",
    [cc::CC_ATTRIBUTE_SECTION] = "section",
    [cc::CC_ATTRIBUTE_MODE] = "mode",
    [cc::CC_ATTRIBUTE_CLEANUP] = "cleanup",
    [cc::CC_ATTRIBUTE_VCC_CATCH] = "vcc_catch",
    [cc::CC_ATTRIBUTE_ALIAS] = "alias",
    [cc::CC_ATTRIBUTE_WEAK] = "weak",
    [cc::CC_ATTRIBUTE_USED] = "used",
    [cc::CC_ATTRIBUTE_UNUSED] = "unused",
    [cc::CC_ATTRIBUTE_NORETURN] = "noreturn",
    [cc::CC_ATTRIBUTE_ALWAYS_INLINE] = "always_inline",
    [cc::CC_ATTRIBUTE_NOINLINE] = "noinline",
    [cc::CC_ATTRIBUTE_GNU_INLINE] = "gnu_inline",
    [cc::CC_ATTRIBUTE_TRANSPARENT_UNION] = "transparent_union",
    [cc::CC_ATTRIBUTE_VISIBILITY] = "visibility",
    [cc::CC_ATTRIBUTE_CONSTRUCTOR] = "constructor",
    [cc::CC_ATTRIBUTE_DESTRUCTOR] = "destructor",
    [cc::CC_ATTRIBUTE_COUNTED_BY] = "counted_by",
    [cc::CC_ATTRIBUTE_VECTOR_SIZE] = "vector_size",
    [cc::CC_ATTRIBUTE_COLD] = "cold",
    [cc::CC_ATTRIBUTE_NONSTRING] = "nonstring",
    [cc::CC_ATTRIBUTE_MAY_ALIAS] = "may_alias",
    [cc::CC_ATTRIBUTE_WEAKREF] = "weakref",
    [cc::CC_ATTRIBUTE_NOINSTR] = "no_instrument_function",
    [cc::CC_ATTRIBUTE_NAKED] = "naked",
    [cc::CC_ATTRIBUTE_NOCF] = "nocf_check",
    [cc::CC_ATTRIBUTE_ERROR] = "error",
    [cc::CC_ATTRIBUTE_OVERLOADABLE] = "overloadable",
    [cc::CC_ATTRIBUTE_TLS_MODEL] = "tls_model",
    [cc::CC_ATTRIBUTE_EXT_VECTOR] = "ext_vector_type",
    [cc::CC_ATTRIBUTE_TARGET] = "target",
    [cc::CC_ATTRIBUTE_PURE] = "pure",
    [cc::CC_ATTRIBUTE_CONST] = "const",
    [cc::CC_ATTRIBUTE_UNAVAILABLE] = "unavailable",
    [cc::CC_ATTRIBUTE_RETURNS_TWICE] = "returns_twice",
    [cc::CC_ATTRIBUTE_DISABLE_TAIL_CALLS] = "disable_tail_calls",
    [cc::CC_ATTRIBUTE_NOT_TAIL_CALLED] = "not_tail_called",
    [cc::CC_ATTRIBUTE_OPTNONE] = "optnone",
    [cc::CC_ATTRIBUTE_PRESERVE_MOST] = "preserve_most",
    [cc::CC_ATTRIBUTE_PRESERVE_ALL] = "preserve_all",
    [cc::CC_ATTRIBUTE_PRESERVE_NONE] = "preserve_none",
    [cc::CC_ATTRIBUTE_GCC_STRUCT] = "gcc_struct",
    [cc::CC_ATTRIBUTE_MS_ABI] = "ms_abi",
    [cc::CC_ATTRIBUTE_SYSV_ABI] = "sysv_abi",
    [cc::CC_ATTRIBUTE_DLLIMPORT] = "dllimport",
    [cc::CC_ATTRIBUTE_DLLEXPORT] = "dllexport",
    [cc::CC_ATTRIBUTE_CDECL] = "cdecl",
    [cc::CC_ATTRIBUTE_STDCALL] = "stdcall",
    [cc::CC_ATTRIBUTE_FASTCALL] = "fastcall",
    [cc::CC_ATTRIBUTE_THISCALL] = "thiscall",
    [cc::CC_ATTRIBUTE_VECTORCALL] = "vectorcall",
    [cc::CC_ATTRIBUTE_PASCAL] = "pascal",
    [cc::CC_ATTRIBUTE_REGCALL] = "regcall",
    [cc::CC_ATTRIBUTE_MUSTTAIL] = "musttail",
    [cc::CC_ATTRIBUTE_DEPRECATED] = "deprecated",
    [cc::CC_ATTRIBUTE_WUR] = "warn_unused_result",
    [cc::CC_ATTRIBUTE_NODISCARD] = "nodiscard",
    [cc::CC_ATTRIBUTE_IFUNC] = "ifunc",
    [cc::CC_ATTRIBUTE_NONNULL] = "nonnull",
    [cc::CC_ATTRIBUTE_FORMAT] = "format",
    [cc::CC_ATTRIBUTE_FORMAT_ARG] = "format_arg",
};

static std::array<uint32_t *, CC_DIRECTORY_COUNT> attribute_directory;

CC_PRIVATE void attribute_table_init()
{
    static bool done;

    if (__atomic_load_n(&done, __ATOMIC_ACQUIRE))
        return;
    for (int i = 1; i < cc::CC_ATTRIBUTE_COUNT; i++) {
        char b[2][64];
        size_t l = strlen(cc::attribute_names[static_cast<size_t>(i)]);

        memset(b, 0, sizeof(b));
        memcpy(b[0], cc::attribute_names[static_cast<size_t>(i)], l);
        b[1][0] = b[1][1] = '_';
        memcpy(b[1] + 2, cc::attribute_names[static_cast<size_t>(i)], l);
        b[1][l + 2] = b[1][l + 3] = '_';
        for (int k = 0; k < 2; k++) {
            size_t selected;
            if (k) {
                selected = l + 4;
            } else {
                selected = l;
            }
            uint32_t id = common::intern_copy(b[k], selected);

            if (!cc::attribute_directory[id >> CC_DIRECTORY_BITS])
                cc::attribute_directory[id >> CC_DIRECTORY_BITS] =
                    static_cast<uint32_t *>(
                        calloc(CC_DIRECTORY_PAGE, sizeof(uint32_t)));
            cc::attribute_directory[id >> CC_DIRECTORY_BITS]
                                   [id & (CC_DIRECTORY_PAGE - 1)] =
                                       static_cast<uint32_t>(i);
        }
    }
    __atomic_store_n(&done, true, __ATOMIC_RELEASE);
}

static int attribute_lookup(uint32_t id)
{
    uint32_t *pg = cc::attribute_directory[id >> CC_DIRECTORY_BITS];

    if (pg) {
        return static_cast<int>(pg[id & (CC_DIRECTORY_PAGE - 1)]);
    } else {
        return 0;
    }
}

CC_PRIVATE uint32_t token_skip_balanced(cc::Context *c)
{
    int depth = 0;
    uint32_t last;

    do { /* (...), [...] or {...} (an initializer's braces) */
        int k = cc::tok(c)->kind;

        last = cc::tok(c)->loc;
        if (k == lex::LEX_TOKEN_LEFT_PAREN || k == lex::LEX_TOKEN_LEFT_SQUARE ||
            k == lex::LEX_TOKEN_LEFT_BRACE)
            depth++;
        else if (k == lex::LEX_TOKEN_RIGHT_PAREN ||
                 k == lex::LEX_TOKEN_RIGHT_SQUARE ||
                 k == lex::LEX_TOKEN_RIGHT_BRACE)
            depth--;
        else if (cc::token_is(c, lex::LEX_TOKEN_EOF))
            cc::report_fatal(c, cc::tok(c)->loc,
                             "unexpected end of file in attribute");
        cc::next(c);
    } while (depth > 0);
    return last;
}

/* a string literal argument; attr: the attribute's name (0: none).  On an error the
   argument is skipped up to its ')', so the caller's cc_token_expect() does not report again */
CC_PRIVATE uint32_t attribute_string_parse(cc::Context *c, uint32_t attr)
{
    uint32_t n;

    if (!cc::token_kind_is_string(cc::tok(c)->kind)) {
        if (attr) {
            int l;
            const char *s = cc::identifier_name(
                attr, &l); /* as written: clang keeps '__alias__' */

            cc::report_error(
                c, cc::tok(c)->loc,
                "expected string literal as argument of '%.*s' attribute", l,
                s);
            for (int d = 0; !cc::token_is(c, lex::LEX_TOKEN_EOF) &&
                            !cc::token_is(c, lex::LEX_TOKEN_SEMICOLON) &&
                            (d || !cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN));
                 cc::next(c))
                d += cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN) -
                     cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN);
        } else {
            cc::report_error(c, cc::tok(c)->loc, "expected string literal");
        }
        return 0;
    }
    n = cc::literal_string_parse(c);
    return AST_NODE(n)->a + 1;
}

CC_PRIVATE int attribute_mode_kind(cc::Context *c, uint32_t id, bool sgn)
{
    int l;
    const char *s = cc::identifier_name(id, &l);
    std::array<char, 16> b = {0};

    if (l > 2 && s[0] == '_' && s[1] == '_')
        s += 2, l -= 4;
    if (l <= 0 || l >= 15)
        return 0;
    memcpy(b.data(), s, static_cast<size_t>(l));
    (void)c;
    if (!strcmp(b.data(), "SF"))
        return cc::AST_TYPE_FLOAT;
    if (!strcmp(b.data(), "DF"))
        return cc::AST_TYPE_DOUBLE;
    if (!strcmp(b.data(), "QI")) {
        if (sgn) {
            return cc::AST_TYPE_SIGNED_CHAR;
        } else {
            return cc::AST_TYPE_UNSIGNED_CHAR;
        }
    }
    if (!strcmp(b.data(), "HI")) {
        if (sgn) {
            return cc::AST_TYPE_SHORT;
        } else {
            return cc::AST_TYPE_UNSIGNED_SHORT;
        }
    }
    if (!strcmp(b.data(), "SI")) {
        if (sgn) {
            return cc::AST_TYPE_INT;
        } else {
            return cc::AST_TYPE_UNSIGNED_INT;
        }
    }
    if (!strcmp(b.data(), "DI"))
        return CC_I64(c, !sgn);
    if (!strcmp(b.data(), "word") || !strcmp(b.data(), "pointer"))
        return CC_INTPTR(c, !sgn); /* the pointer's width */
    if (!strcmp(b.data(), "TI")) {
        if (sgn) {
            return cc::AST_TYPE_INT128;
        } else {
            return cc::AST_TYPE_UINT128;
        }
    }
    return 0;
}

#include "attrnames.inc"
#include "attrnames-x86.inc"
#include "attrnames-win64.inc"

/* x86-64: name in one of its sorted lists (gen-x86data.sh, gen-win64data.sh) */
static bool attribute_x86_is_known(const char *const *tab, size_t n,
                                   const char *k, size_t kn)
{
    size_t lo = 0, hi = n;

    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strncmp(tab[mid], k, kn);

        if (!r && tab[mid][kn])
            r = 1;
        if (!r)
            return true;
        if (r < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return false;
}

/* name without __x__, as clang normalises it */
static void attribute_name_normalize(const char **s, size_t *n)
{
    if (*n >= 4 && (*s)[0] == '_' && (*s)[1] == '_' && (*s)[*n - 2] == '_' &&
        (*s)[*n - 1] == '_')
        *s += 2, *n -= 4;
}

/* scope of a [[...]] attribute as clang prints it: "" (none), "gnu::", "clang::" */
static const auto attribute_scopes =
    std::to_array<const char *const>({"", "gnu::", "clang::"});

/*
 * whether clang knows attribute s for the target: GNU syntax (scope < 0, its
 * __has_attribute), or [[scope::s]] (__has_c_attribute)
 */
static bool attribute_is_known(cc::Context *c, int scope, const char *s,
                               size_t n)
{
    int bit =
        1 << (c->o->target == pp::PP_WASM32 ? pp::PP_WASM64 : c->o->target);
    size_t lo = 0, hi = scope < 0 ? sizeof(cc_attribute_gnu_names) /
                                        sizeof(cc_attribute_gnu_names[0])
                                  : sizeof(cc_attribute_c_names) /
                                        sizeof(cc_attribute_c_names[0]);
    std::array<char, 160> k;

    cc::attribute_name_normalize(&s, &n);
    if (scope >= 0) {
        int l = snprintf(k.data(), sizeof(k), "%s%.*s",
                         cc::attribute_scopes[static_cast<size_t>(scope)],
                         static_cast<int>(n), s);

        if (l < 0 || static_cast<size_t>(l) >= sizeof(k))
            return false;
        if (CC_WIN64(c))
            return cc::attribute_x86_is_known(
                c_attrs_win64, sizeof(c_attrs_win64) / sizeof(*c_attrs_win64),
                k.data(), static_cast<size_t>(l));
        if (CC_X86_64(c))
            return cc::attribute_x86_is_known(
                cc_attribute_c_x86_names,
                sizeof(cc_attribute_c_x86_names) /
                    sizeof(*cc_attribute_c_x86_names),
                k.data(), static_cast<size_t>(l));
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            int r = strcmp(cc_attribute_c_names[mid].name, k.data());

            if (!r)
                return cc_attribute_c_names[mid].on & bit;
            if (r < 0)
                lo = mid + 1;
            else
                hi = mid;
        }
        return false;
    }
    if (CC_WIN64(c))
        return cc::attribute_x86_is_known(
            gnu_attrs_win64, sizeof(gnu_attrs_win64) / sizeof(*gnu_attrs_win64),
            s, n);
    if (CC_X86_64(c))
        return cc::attribute_x86_is_known(
            cc_attribute_gnu_x86_names,
            sizeof(cc_attribute_gnu_x86_names) /
                sizeof(*cc_attribute_gnu_x86_names),
            s, n);
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strncmp(cc_attribute_gnu_names[mid].name, s, n);

        if (!r && cc_attribute_gnu_names[mid].name[n])
            r = 1;
        if (!r)
            return cc_attribute_gnu_names[mid].on & bit;
        if (r < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return false;
}

/* Levenshtein distance (clang's StringRef::cc_attribute_edit_distance with replacements) */
static unsigned attribute_edit_distance(const char *a, size_t na, const char *b,
                                        size_t nb)
{
    std::array<unsigned, 128> row;

    if (nb >= 128)
        return ~0u;
    for (size_t j = 0; j <= nb; j++)
        row[j] = static_cast<unsigned>(j);
    for (size_t i = 1; i <= na; i++) {
        unsigned prev = row[0];

        row[0] = static_cast<unsigned>(i);
        for (size_t j = 1; j <= nb; j++) {
            unsigned old = row[j], v = prev + (a[i - 1] != b[j - 1]);

            if (row[j - 1] + 1 < v)
                v = row[j - 1] + 1;
            if (old + 1 < v)
                v = old + 1;
            row[j] = v;
            prev = old;
        }
    }
    return row[nb];
}

/*
 * clang's tryGetCorrectedAttrName with its SimpleTypoCorrection: the first
 * nearest spelling within (n + 2) / 3 edits, candidates whose length differs
 * by d skipped unless n / d >= 3; then only if clang knows it.
 */
static const char *attribute_name_correction(cc::Context *c, int scope,
                                             const char *s, size_t n)
{
    unsigned max, best;
    const char *bn = nullptr;

    cc::attribute_name_normalize(&s, &n);
    max = static_cast<unsigned>(n + 2) / 3, best = max + 1;
    for (auto cc_attribute_spelling : cc_attribute_spellings) {
        size_t cn = strlen(cc_attribute_spelling),
               ld = cn > n ? cn - n : n - cn;
        unsigned d;

        if (ld && n / ld < 3)
            continue;
        d = cc::attribute_edit_distance(s, n, cc_attribute_spelling, cn);
        if (d < best)
            best = d, bn = cc_attribute_spelling;
    }
    if (!bn || !best || !cc::attribute_is_known(c, scope, bn, strlen(bn)))
        return nullptr;
    return bn;
}

/* GNU __attribute__((...)) and C23 [[...]] (gnu::name is the GNU attribute) */
__attribute__((noinline)) CC_PRIVATE void
attribute_list_parse_slow(cc::Context *c, attrs *a)
{
    for (;;) {
        bool std = cc::token_at_standard_attribute(c);
        int close;
        if (std) {
            close = lex::LEX_TOKEN_RIGHT_SQUARE;
        } else {
            close = lex::LEX_TOKEN_RIGHT_PAREN;
        }
        const char *cs;
        if (std) {
            cs = "']'";
        } else {
            cs = "')'";
        }

        if (!std && !cc::token_is_keyword(c, cc::KW___attribute__) &&
            !cc::token_is_keyword(c, cc::KW___attribute))
            break;
        bool srcbr =
            std &&
            !(cc::tok(c)->flags &
              pp::PP_TOKEN_FLAG_FROM_MACRO); /* [[ written in the source */

        cc::next(c);
        if (std) {
            cc::next(c);
        } else {
            cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
            cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
        }
        while (!cc::token_is(c, close)) {
            pp::ptok *t = cc::tok(c);
            int an,
                scope =
                    std ? 0
                        : -1; /* cc_attribute_scopes index; -1: GNU syntax */
            uint32_t loc = t->loc, sloc = t->loc, sid = 0, aid;

            if (cc::token_accept(c, lex::LEX_TOKEN_COMMA))
                continue;
            if (std && t->kind == lex::LEX_TOKEN_NUMBER && t->len == 1 &&
                t->s[0] == '1' && (t->flags & pp::PP_TOKEN_FLAG_FROM_MACRO) &&
                cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_COLON_COLON &&
                srcbr && pp::location_spells(c->p, loc, "__clang__", 9)) {
                /* [[__clang__::x]] as written (not through a macro): clang warns and takes it as clang:: */
                pp::diag_span r = {.b = loc,
                                   .e = pp::token_end_find(c->p, loc)};
                pp::diag_fixit fx = {
                    .b = loc,
                    .e = pp::token_end_find(c->p, loc),
                    .s = "_Clang",
                    .app = DIAG_APPLICABILITY_NAME}; /* (__clang__ itself) */

                pp::diag_info d = {.what = "warning",
                                   .loc = loc,
                                   .r = &r,
                                   .nr = 1,
                                   .fx = &fx,
                                   .nfx = 1,
                                   .ms = "1",
                                   .mlen =
                                       1}; /* the note at the macro's body */

                pp::diag_warning_report(
                    c->p, "ignored-attributes", true, nullptr, &d,
                    "'__clang__' is a predefined macro name, not an attribute "
                    "scope specifier; did you mean '_Clang' instead?");
                t->kind = lex::LEX_TOKEN_IDENTIFIER,
                t->id = common::intern_cstr("_Clang");
            }
            if (t->kind != lex::LEX_TOKEN_IDENTIFIER &&
                !(std && cc::token_keyword(t)))
                cc::token_expect(c, close, cs); /* clang: expected ']' or ')' */
            if (std &&
                cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_COLON_COLON) {
                /* vendor::name: gnu and clang name GNU attributes, others are ignored */
                const common::vident *ns = &common::intern_ents[t->id];
                bool cl = (ns->len == 5 && !memcmp(ns->s, "clang", 5)) ||
                          (ns->len == 6 && !memcmp(ns->s, "_Clang", 6));
                bool gnu = (ns->len == 3 && !memcmp(ns->s, "gnu", 3)) ||
                           (ns->len == 7 && !memcmp(ns->s, "__gnu__", 7)) || cl;

                sloc = t->loc, sid = t->id;
                if (cl) {
                    scope = 2;
                } else if (gnu) {
                    scope = 1;
                } else {
                    scope = 3;
                }

                cc::next(c);
                cc::next(c);
                t = cc::tok(c);
                loc = t->loc;
                if (t->kind != lex::LEX_TOKEN_IDENTIFIER &&
                    !cc::token_keyword(t))
                    cc::report_fatal(c, loc, "expected attribute name");
                if (!gnu) { /* other vendors: ignored, with clang's warning */
                    uint32_t end = t->loc;
                    const common::vident *sn = &common::intern_ents[sid],
                                         *nm = &common::intern_ents[t->id];

                    cc::next(c);
                    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN))
                        end = cc::token_skip_balanced(c);
                    {
                        pp::diag_span r = {.b = sloc,
                                           .e = pp::token_end_find(c->p, end)};

                        cc::report_warning(
                            c, "unknown-attributes", true, nullptr, sloc, &r, 1,
                            nullptr, 0,
                            "unknown attribute '%.*s::%.*s' ignored",
                            static_cast<int>(sn->len), sn->s,
                            static_cast<int>(nm->len), nm->s);
                    }
                    continue;
                }
            }
            aid = t->id; /* t is gone after next() */
            an = cc::attribute_lookup(aid);
            if (!an && cc::token_keyword(t) == cc::KW_const)
                an = cc::CC_ATTRIBUTE_NONE;
            const uint32_t tid =
                t->id; /* t is the queue head: stale after next() */

            if (an >= cc::CC_ATTRIBUTE_GCC_STRUCT &&
                !cc::attribute_is_known(c, scope, common::intern_ents[tid].s,
                                        common::intern_ents[tid].len))
                an = cc::
                    CC_ATTRIBUTE_NONE; /* (dllimport on Linux, ms_abi on arm64: clang's unknown attribute) */
            cc::next(c);
            switch (an) {
            case cc::CC_ATTRIBUTE_ALIGNED:
                if (cc::token_accept(c, lex::LEX_TOKEN_LEFT_PAREN)) {
                    i128 v;

                    cc::constant_expression_parse(c, &v, nullptr);
                    cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                    if (v <= 0 || (v & (v - 1)))
                        cc::report_error(
                            c, loc, "requested alignment is not a power of 2");
                    else if (static_cast<uint32_t>(v) > a->aligned)
                        a->aligned = static_cast<uint32_t>(v);
                } else if (16 > a->aligned) {
                    a->aligned = 16;
                }
                continue;
            case cc::CC_ATTRIBUTE_TARGET: {
                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                uint32_t ts = cc::attribute_string_parse(c, aid);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                cc::x86_target_attribute_parse(c, a, ts, loc);
                continue;
            }
            case cc::CC_ATTRIBUTE_IFUNC:
                a->ifunc = 1;
                an = cc::CC_ATTRIBUTE_ALIAS;
                __attribute__((fallthrough));
            case cc::CC_ATTRIBUTE_SECTION:
            case cc::CC_ATTRIBUTE_ALIAS:
            case cc::CC_ATTRIBUTE_VISIBILITY:
                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                {
                    uint32_t sloc2 = cc::tok(c)->loc;
                    uint32_t s = cc::attribute_string_parse(c, aid);

                    if (an == cc::CC_ATTRIBUTE_SECTION &&
                        c->o->target == pp::PP_DARWIN && s &&
                        !strchr(c->strs[s - 1].s, ','))
                        cc::report_error(
                            c, sloc2,
                            "argument to 'section' attribute is not valid for "
                            "this target: "
                            "mach-o section specifier requires a segment and "
                            "section separated by a comma");
                    if (an == cc::CC_ATTRIBUTE_SECTION)
                        a->section = s;
                    else if (an == cc::CC_ATTRIBUTE_ALIAS)
                        a->alias = s;
                    else
                        a->visibility = s;
                }
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                continue;
            case cc::CC_ATTRIBUTE_TLS_MODEL: {
                if (!cc::token_accept(c, lex::LEX_TOKEN_LEFT_PAREN)) {
                    cc::report_error(
                        c, loc, "'tls_model' attribute takes one argument");
                    continue;
                }
                uint32_t argloc = cc::tok(c)->loc, si = 0;
                bool empty = cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN);

                if (!empty)
                    si = cc::attribute_string_parse(c, aid);
                if (empty || cc::token_is(c, lex::LEX_TOKEN_COMMA)) {
                    cc::report_error(
                        c, loc, "'tls_model' attribute takes one argument");
                    while (!cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN) &&
                           !cc::token_is(c, lex::LEX_TOKEN_EOF) &&
                           !cc::token_is(c, lex::LEX_TOKEN_SEMICOLON)) {
                        if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN))
                            cc::token_skip_balanced(c);
                        else
                            cc::next(c);
                    }
                } else if (si) {
                    auto model = static_cast<uint8_t>(
                        cc::tls_model_parse(c->strs[si - 1].s));

                    if (!model)
                        cc::report_error(
                            c, argloc,
                            "tls_model must be \"global-dynamic\", "
                            "\"local-dynamic\", \"initial-exec\" "
                            "or \"local-exec\"");
                    else
                        a->tlsmodel = model, a->tlsloc = loc;
                }
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                continue;
            }
            case cc::CC_ATTRIBUTE_MODE:
                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                    a->mode = cc::tok(c)->id;
                cc::next(c);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                continue;
            case cc::CC_ATTRIBUTE_CLEANUP:
                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER)) {
                    uint32_t s = cc::symbol_lookup(c, cc::tok(c)->id);

                    if (!s || c->syms[s].kind != cc::AST_SYMBOL_FUNCTION)
                        cc::report_error(
                            c, cc::tok(c)->loc,
                            "'cleanup' argument is not a function");
                    a->cleanup = s;
                    cc::ast_builder_exceptions_ready(c, false);
                    if (s)
                        c->syms[s].flags |= cc::AST_SYMBOL_FLAG_REFERENCED |
                                            cc::AST_SYMBOL_FLAG_USED;
                }
                cc::next(c);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                continue;
            case cc::CC_ATTRIBUTE_VCC_CATCH: {
                /* vcc_catch(exception, type, &&label, ...): a try block's catch scope (doc/PLAN-vir-eh.md E3), the
                   test hook for ast_builder_try: the scope of the variable this is on; an unwinding exception
                   whose type matches `type` (a _ZTI symbol, 0: any) continues at the label with the exception
                   pointer stored in the variable `exception` (void *) */
                std::array<uint32_t, 1 + 2 * 16> items;
                uint32_t n = 0;

                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                items[n++] = cc::symbol_lookup(c, cc::tok(c)->id);
                cc::next(c);
                while (cc::token_accept(c, lex::LEX_TOKEN_COMMA) &&
                       n + 2 <= 1 + 2 * 16) {
                    uint32_t ty = 0;

                    if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                        ty = cc::symbol_lookup(c, cc::tok(c)->id);
                    cc::next(c);
                    cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
                    cc::token_expect(c, lex::LEX_TOKEN_AMPERSAND_AMPERSAND,
                                     "'&&'");
                    items[n++] = ty;
                    items[n++] =
                        cc::label_reference(c, cc::tok(c)->id, cc::tok(c)->loc);
                    cc::next(c);
                }
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                a->catch_list = cc::ast_builder_list(c, items.data(), n);
                a->catch_count = (n - 1) / 2;
                a->cleanup = items[0];
                c->syms[items[0]].flags |= cc::
                    AST_SYMBOL_FLAG_ADDRESS_TAKEN; /* (the landing pad stores it) */
                cc::ast_builder_exceptions_ready(c, true);
                continue;
            }
            case cc::CC_ATTRIBUTE_COUNTED_BY:
                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                    a->counted_by = cc::tok(c)->id;
                cc::next(c);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                continue;
            case cc::CC_ATTRIBUTE_MUSTTAIL:
                if (scope == 1) { /* gnu::musttail: unknown to clang */
                    cc::report_warning(c, "unknown-attributes", true, nullptr,
                                       loc, nullptr, 0, nullptr, 0,
                                       "unknown attribute 'gnu::musttail' "
                                       "ignored");
                    break;
                }
                if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
                    cc::report_error(c, loc,
                                     "'musttail' attribute takes no arguments");
                    cc::token_skip_balanced(c);
                }
                a->musttail = loc;
                continue;
            case cc::CC_ATTRIBUTE_PURE:
            case cc::
                CC_ATTRIBUTE_CONST: /* (-Wunused-value: a discarded call) */
            {
                if (an == cc::CC_ATTRIBUTE_PURE) {
                    a->pure = 1;
                } else {
                    a->pure = 2;
                }
            } break;
            case cc::CC_ATTRIBUTE_VECTOR_SIZE: {
                i128 v;

                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                cc::constant_expression_parse(c, &v, nullptr);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                if (v <= 0 || (v & (v - 1)) || v > 1024)
                    cc::report_error(c, loc, "invalid vector size");
                else
                    a->vecsize = static_cast<uint32_t>(v);
                continue;
            }
            case cc::
                CC_ATTRIBUTE_DEPRECATED: /* deprecated or deprecated("msg"[, "replacement"]) */
            case cc::
                CC_ATTRIBUTE_UNAVAILABLE: /* unavailable or unavailable("msg") */
                a->depr = loc, a->deprmsg = 0,
                a->unavail = an == cc::CC_ATTRIBUTE_UNAVAILABLE;
                if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN) &&
                    cc::token_kind_is_string(cc::token_peek(c, 1)->kind)) {
                    cc::next(c);
                    a->deprmsg = cc::attribute_string_parse(c, aid);
                    if (cc::token_accept(c, lex::LEX_TOKEN_COMMA) &&
                        cc::token_kind_is_string(cc::tok(c)->kind))
                        cc::attribute_string_parse(
                            c, aid); /* (the replacement, for a fix-it) */
                    cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                }
                break;
            case cc::CC_ATTRIBUTE_WUR:
                a->wur = 1;
                break;
            case cc::CC_ATTRIBUTE_NONNULL: /* nonnull or nonnull(i, ...) */
                if (!cc::token_accept(c, lex::LEX_TOKEN_LEFT_PAREN)) {
                    a->nonnull |= 1;
                    continue;
                }
                if (cc::token_accept(c, lex::LEX_TOKEN_RIGHT_PAREN)) {
                    a->nonnull |= 1;
                    continue;
                }
                for (;;) {
                    i128 v;

                    cc::constant_expression_parse(c, &v, nullptr);
                    if (v >= 1 && v <= 31)
                        a->nonnull |= 1u << v;
                    if (!cc::token_accept(c, lex::LEX_TOKEN_COMMA))
                        break;
                }
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                continue;
            case cc::
                CC_ATTRIBUTE_FORMAT_ARG: { /* format_arg(i): the call returns its i-th argument's format */
                i128 v = 0;

                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                cc::constant_expression_parse(c, &v, nullptr);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                if (v >= 1 && v <= 255) {
                    a->fmtarg = static_cast<uint8_t>(v);
                } else {
                    a->fmtarg = 0;
                }
                continue;
            }
            case cc::
                CC_ATTRIBUTE_FORMAT: { /* format(archetype, fmt, first): printf checked by -Wformat */
                uint32_t arch = 0;
                i128 fi = 0, fa = 0;

                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                if (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER)) {
                    auto l = static_cast<size_t>(
                        cc::identifier_length(cc::tok(c)->id));
                    const char *n = cc::identifier_string(cc::tok(c)->id);

                    if ((l == 6 && !memcmp(n, "printf", 6)) ||
                        (l == 10 && !memcmp(n, "__printf__", 10)) ||
                        (l == 10 && !memcmp(n, "gnu_printf", 10)) ||
                        (l == 14 && !memcmp(n, "__gnu_printf__", 14)))
                        arch = 1;
                    cc::next(c);
                }
                if (cc::token_accept(c, lex::LEX_TOKEN_COMMA)) {
                    cc::constant_expression_parse(c, &fi, nullptr);
                    if (cc::token_accept(c, lex::LEX_TOKEN_COMMA))
                        cc::constant_expression_parse(c, &fa, nullptr);
                }
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                if (arch && fi >= 1 && fi <= 255 && fa >= 0 && fa <= 255) {
                    a->fmt = arch << 16 | static_cast<uint32_t>(fi) << 8 |
                             static_cast<uint32_t>(fa);
                } else {
                    a->fmt = 0;
                }
                continue;
            }
            case cc::CC_ATTRIBUTE_NODISCARD:
                a->wur = 2;
                break;
            case cc::
                CC_ATTRIBUTE_EXT_VECTOR: { /* ext_vector_type(AST_NODE): AST_NODE elements (typedefs only) */
                i128 v;

                cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
                cc::constant_expression_parse(c, &v, nullptr);
                cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                if (v <= 0 || v > 4096)
                    cc::report_error(c, loc, "invalid vector size");
                else
                    a->extvec = static_cast<uint32_t>(v);
                continue;
            }
            case cc::CC_ATTRIBUTE_MS_STRUCT:
            case cc::CC_ATTRIBUTE_GCC_STRUCT:
                if (an == cc::CC_ATTRIBUTE_MS_STRUCT ? a->gcc_struct
                                                     : a->ms_struct) {
                    cc::report_error(
                        c, loc, "'%s' and '%s' attributes are not compatible",
                        an == cc::CC_ATTRIBUTE_MS_STRUCT ? "ms_struct"
                                                         : "gcc_struct",
                        an == cc::CC_ATTRIBUTE_MS_STRUCT ? "gcc_struct"
                                                         : "ms_struct");
                    cc::report_note(c,
                                    an == cc::CC_ATTRIBUTE_MS_STRUCT
                                        ? a->gcc_struct
                                        : a->ms_struct,
                                    "conflicting attribute is here");
                } else if (an == cc::CC_ATTRIBUTE_MS_STRUCT) {
                    a->ms_struct = loc;
                } else {
                    a->gcc_struct = loc;
                }
                break;
            case cc::CC_ATTRIBUTE_MS_ABI:
            case cc::CC_ATTRIBUTE_SYSV_ABI:
                a->fnabi = an == cc::CC_ATTRIBUTE_MS_ABI ? cc::CC_FNABI_MS
                                                         : cc::CC_FNABI_SYSV,
                a->fnabi_loc = loc;
                break;
            case cc::CC_ATTRIBUTE_DLLIMPORT:
                if (a->dll != cc::CC_DLLEXPORT)
                    a->dll = cc::CC_DLLIMPORT;
                break; /* (dllexport wins, as clang) */
            case cc::CC_ATTRIBUTE_DLLEXPORT:
                a->dll = cc::CC_DLLEXPORT;
                break;
            case cc::CC_ATTRIBUTE_STDCALL:
            case cc::CC_ATTRIBUTE_FASTCALL:
            case cc::CC_ATTRIBUTE_THISCALL:
            case cc::CC_ATTRIBUTE_PASCAL:
                /* x86-64: 32-bit conventions; Windows ignores all but pascal silently (clang) */
                if (an == cc::CC_ATTRIBUTE_PASCAL || !CC_WIN64(c)) {
                    const common::vident *nm = &common::intern_ents[tid];
                    pp::diag_span r = {.b = loc,
                                       .e = pp::token_end_find(c->p, loc)};

                    cc::report_warning(c, "ignored-attributes", true, nullptr,
                                       loc, &r, 1, nullptr, 0,
                                       "'%.*s' calling convention is not "
                                       "supported for this target",
                                       static_cast<int>(nm->len), nm->s);
                }
                break;
            case cc::CC_ATTRIBUTE_CDECL:
            case cc::CC_ATTRIBUTE_VECTORCALL:
            case cc::CC_ATTRIBUTE_REGCALL:
                break; /* x86-64: the target's own convention */
            case cc::CC_ATTRIBUTE_PACKED:
                a->packed = 1;
                break;
            case cc::CC_ATTRIBUTE_WEAK:
                a->weak = 1;
                break;
            case cc::CC_ATTRIBUTE_USED:
                a->used = 1;
                break;
            case cc::CC_ATTRIBUTE_UNUSED:
                a->unused = 1;
                break;
            case cc::CC_ATTRIBUTE_NORETURN:
                a->noreturn = 1;
                break;
            case cc::CC_ATTRIBUTE_ALWAYS_INLINE:
                a->always_inline = 1;
                break;
            case cc::CC_ATTRIBUTE_INTERRUPT:
                a->interrupt = 1;
                a->noinline = 1;
                break;
            case cc::CC_ATTRIBUTE_NOINLINE:
                a->noinline = 1;
                break;
            case cc::CC_ATTRIBUTE_PRESERVE_MOST:
            case cc::CC_ATTRIBUTE_PRESERVE_ALL:
                if (CC_WIN64(c) || c->o->target == pp::PP_WASM64) {
                    cc::report_error(
                        c, loc, "'%s' is not supported for this target",
                        cc::attribute_names[static_cast<size_t>(an)]);
                } else if (an == cc::CC_ATTRIBUTE_PRESERVE_ALL) {
                    a->preserve = AST_PRESERVE_ALL;
                } else if (a->preserve != AST_PRESERVE_ALL) {
                    a->preserve = AST_PRESERVE_MOST;
                }
                break;
            case cc::CC_ATTRIBUTE_PRESERVE_NONE:
                /* its arguments travel in other registers: a call or a
                   definition compiled as the C convention's is wrong */
                cc::report_error(c, loc, "'preserve_none' is not supported");
                break;
            case cc::CC_ATTRIBUTE_NOINSTR:
                a->noinstr = 1;
                break;
            case cc::CC_ATTRIBUTE_RETURNS_TWICE:
                a->flags |= CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE;
                break;
            case cc::CC_ATTRIBUTE_DISABLE_TAIL_CALLS:
                a->flags |= CC_ATTRIBUTE_FLAG_TAIL_DISABLE;
                break;
            case cc::CC_ATTRIBUTE_NOT_TAIL_CALLED:
                a->flags |= CC_ATTRIBUTE_FLAG_TAIL_NOT_CALLED;
                break;
            case cc::CC_ATTRIBUTE_OPTNONE:
                a->flags |= CC_ATTRIBUTE_FLAG_OPTNONE;
                break;
            case cc::CC_ATTRIBUTE_OVERLOADABLE:
                a->overloadable = 1;
                break;
            case cc::CC_ATTRIBUTE_GNU_INLINE:
                a->gnu_inline = 1;
                break;
            case cc::CC_ATTRIBUTE_TRANSPARENT_UNION:
                a->transparent = 1;
                break;
            case cc::CC_ATTRIBUTE_CONSTRUCTOR:
            case cc::CC_ATTRIBUTE_DESTRUCTOR:
                if (an == cc::CC_ATTRIBUTE_CONSTRUCTOR)
                    a->constructor = 1;
                else
                    a->destructor = 1;
                if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
                    /* the priority: lower runs first */
                    i128 v;

                    cc::next(c);
                    cc::constant_expression_parse(c, &v, nullptr);
                    cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                    if (v < 0 || v > 65535)
                        cc::report_error(c, loc, "'%s' priority out of range",
                                         an == cc::CC_ATTRIBUTE_CONSTRUCTOR
                                             ? "constructor"
                                             : "destructor");
                    else
                        a->prio = static_cast<uint16_t>(v);
                }
                continue;
            case cc::CC_ATTRIBUTE_COLD:
                a->cold = 1;
                break;
            case cc::CC_ATTRIBUTE_NONSTRING:
                a->nonstring = 1;
                break;
            case cc::CC_ATTRIBUTE_MAY_ALIAS:
                a->may_alias = 1;
                break;
            case cc::
                CC_ATTRIBUTE_ERROR: /* a call left after folding is a build error */
                a->error_fn = 1;
                if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN) &&
                    cc::token_kind_is_string(cc::token_peek(c, 1)->kind)) {
                    cc::next(c);
                    a->errmsg = cc::attribute_string_parse(c, aid);
                    cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
                }
                break;
            default:
                break;
            }
            {
                uint32_t end = loc;
                const common::vident *nm = &common::intern_ents[tid];

                if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN))
                    end = cc::token_skip_balanced(c);
                if (an == cc::CC_ATTRIBUTE_NONE &&
                    !cc::attribute_is_known(c, scope, nm->s, nm->len)) {
                    /* [[gnu::x]]: from the scope, printed as gnu:: (also for __gnu__::) */
                    const char *sp;
                    if (scope > 0) {
                        sp = cc::attribute_scopes[static_cast<size_t>(scope)];
                    } else {
                        sp = "";
                    }
                    pp::diag_span r = {.b = sloc,
                                       .e = pp::token_end_find(c->p, end)};
                    const char *fix =
                        cc::attribute_name_correction(c, scope, nm->s, nm->len);
                    const char *ns = nm->s;
                    size_t nn = nm->len;

                    if (scope >=
                        0) /* [[__x__]] prints as x, __attribute__((__x__)) as written */
                        cc::attribute_name_normalize(&ns, &nn);

                    if (fix) {
                        std::array<char, 160> fb;
                        pp::diag_fixit fx = {.b = sloc,
                                             .e = pp::token_end_find(c->p, loc),
                                             .s = fb.data(),
                                             .app = 0};

                        snprintf(fb.data(), sizeof(fb), "%s%s", sp, fix);
                        cc::report_warning(
                            c, "unknown-attributes", true, nullptr, sloc, &r, 1,
                            &fx, 1,
                            "unknown attribute '%s%.*s' ignored; "
                            "did you mean '%s'?",
                            sp, static_cast<int>(nn), ns, fb.data());
                    } else {
                        cc::report_warning(c, "unknown-attributes", true,
                                           nullptr, sloc, &r, 1, nullptr, 0,
                                           "unknown attribute '%s%.*s' ignored",
                                           sp, static_cast<int>(nn), ns);
                    }
                }
            }
        }
        cc::token_expect(c, close, cs);
        cc::token_expect(c, close, cs);
    }
}

/* the 0/1 flags packed .. noinstr are 18 contiguous bytes after the u32 fields */
_Static_assert(offsetof(attrs, packed) % sizeof(uint32_t) == 0 &&
                   offsetof(attrs, noinstr) == offsetof(attrs, packed) + 17 &&
                   offsetof(attrs, pure) == offsetof(attrs, noinstr) + 1 &&
                   offsetof(attrs, unavail) == offsetof(attrs, pure) + 1,
               "attrs layout");

CC_PRIVATE void attribute_merge(attrs *to, const attrs *from)
{
    if (cc::attribute_is_empty(from))
        return;
    if (from->x86_target)
        to->x86_features = from->x86_features, to->x86_target = 1;
    if (from->aligned > to->aligned)
        to->aligned = from->aligned;
    if (from->interrupt)
        to->interrupt = from->interrupt;
    if (from->preserve > to->preserve)
        to->preserve = from->preserve;
    if (from->ms_struct)
        to->ms_struct = from->ms_struct;
    if (from->gcc_struct)
        to->gcc_struct = from->gcc_struct;
    if (from->fnabi)
        to->fnabi = from->fnabi, to->fnabi_loc = from->fnabi_loc;
    if (from->dll > to->dll)
        to->dll = from->dll;
    if (from->section)
        to->section = from->section;
    if (from->alias)
        to->alias = from->alias;
    if (from->asmname)
        to->asmname = from->asmname;
    if (from->cleanup)
        to->cleanup = from->cleanup;
    if (from->catch_count)
        to->catch_list = from->catch_list, to->catch_count = from->catch_count;
    if (from->mode)
        to->mode = from->mode;
    if (from->vecsize)
        to->vecsize = from->vecsize;
    if (from->extvec)
        to->extvec = from->extvec;
    if (from->depr)
        to->depr = from->depr, to->deprmsg = from->deprmsg,
        to->unavail = from->unavail;
    if (from->wur)
        to->wur = from->wur;
    if (from->ifunc)
        to->ifunc = from->ifunc;
    to->nonnull |= from->nonnull;
    if (from->fmt)
        to->fmt = from->fmt;
    if (from->fmtarg)
        to->fmtarg = from->fmtarg;
    if (from->counted_by)
        to->counted_by = from->counted_by;
    if (from->visibility)
        to->visibility = from->visibility;
    if (from->errmsg)
        to->errmsg = from->errmsg;
    if (from->prio)
        to->prio = from->prio;
    if (from->tlsmodel)
        to->tlsmodel = from->tlsmodel, to->tlsloc = from->tlsloc;
    if (from->pure)
        to->pure = from->pure;
    to->flags |= from->flags;
    /* the 0/1 flags packed .. noinstr: or them bytewise */
    {
        char *t = reinterpret_cast<char *>(&to->packed);
        const char *f = reinterpret_cast<const char *>(&from->packed);
        uint64_t a, b;

        memcpy(&a, t, 8), memcpy(&b, f, 8), a |= b, memcpy(t, &a, 8);
        memcpy(&a, t + 8, 8), memcpy(&b, f + 8, 8), a |= b,
            memcpy(t + 8, &a, 8);
        t[16] |= f[16], t[17] |= f[17];
    }
}

/* GNU asm("label") after a declarator: the location of the label's string,
   0 none */
CC_PRIVATE uint32_t asm_label_parse(cc::Context *c, attrs *a)
{
    int kw = cc::token_keyword(cc::tok(c));

    if (kw != cc::KW_asm && kw != cc::KW___asm__ && kw != cc::KW___asm)
        return 0;
    if (kw == cc::KW_asm)
        CC_REPORT_EXTENSION_MICROSOFT(c, "asm", "language-extension-token",
                                      cc::warning_group_pedantic,
                                      cc::tok(c)->loc, "extension used");
    cc::next(c);
    cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
    uint32_t loc = cc::tok(c)->loc;

    a->asmname = cc::attribute_string_parse(c, 0);
    cc::token_expect(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
    return loc;
}

} // namespace cc
