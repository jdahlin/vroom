/* vcc front end: attribute tables, parsing, merging, typo correction and asm labels */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"
#include "attrnames.h"
#include "attrnames-x86.h"
#include "attrnames-win64.h"
#include "attrnames-wasm.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- attributes ---------------- */

enum {
    CcAttributeNone,
    CcAttributeInterrupt,
    CcAttributeMsStruct,
    CcAttributeAligned,
    CcAttributePacked,
    CcAttributeSection,
    CcAttributeMode,
    CcAttributeCleanup,
    CcAttributeVccCatch,
    CcAttributeAlias,
    CcAttributeWeak,
    CcAttributeUsed,
    CcAttributeUnused,
    CcAttributeNoreturn,
    CcAttributeAlwaysInline,
    CcAttributeNoinline,
    CcAttributeGnuInline,
    CcAttributeTransparentUnion,
    CcAttributeVisibility,
    CcAttributeConstructor,
    CcAttributeDestructor,
    CcAttributeImportModule, /* WebAssembly */
    CcAttributeImportName,
    CcAttributeExportName,
    CcAttributeCountedBy,
    CcAttributeVectorSize,
    CcAttributeCold,
    CcAttributeNonstring,
    CcAttributeMayAlias,
    CcAttributeWeakref,
    CcAttributeNaked,
    CcAttributeNocf,
    CcAttributeError,
    CcAttributeOverloadable,
    CcAttributeEnableIf,
    CcAttributePassObjectSize,
    CcAttributeNoinstr,
    CcAttributeTlsModel,
    CcAttributeExtVector,
    CcAttributeDeprecated,
    CcAttributeWur,
    CcAttributeNodiscard,
    CcAttributeIfunc,
    CcAttributeNonnull,
    CcAttributeFormat,
    CcAttributeFormatArg,
    CcAttributePure,
    CcAttributeConst,
    CcAttributeUnavailable,
    CcAttributeTarget,
    CcAttributeReturnsTwice,
    CcAttributeDisableTailCalls,
    CcAttributeNotTailCalled,
    CcAttributeOptnone,
    CcAttributePreserveMost,
    CcAttributePreserveAll,
    CcAttributePreserveNone,
    /* from here on only where clang knows them for the target (cc_attribute_is_known): else "unknown attribute" */
    CcAttributeGccStruct,
    CcAttributeMsAbi,
    CcAttributeSysvAbi,
    CcAttributeDllimport,
    CcAttributeDllexport,
    CcAttributeCdecl,
    CcAttributeStdcall,
    CcAttributeFastcall,
    CcAttributeThiscall,
    CcAttributeVectorcall,
    CcAttributePascal,
    CcAttributeRegcall,
    CcAttributeMusttail,
    CcAttributeNodebug,
    CcAttributeNoStackProtector,
    CcAttributeAddressSpace,
    CcAttributeCount
};

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static constexpr auto attribute_names =
    common::indexed_table<const char *, cc::CcAttributeCount>(
        {{cc::CcAttributeInterrupt, "interrupt"},
         {cc::CcAttributeMsStruct, "ms_struct"},
         {cc::CcAttributeAligned, "aligned"},
         {cc::CcAttributePacked, "packed"},
         {cc::CcAttributeSection, "section"},
         {cc::CcAttributeMode, "mode"},
         {cc::CcAttributeCleanup, "cleanup"},
         {cc::CcAttributeVccCatch, "vcc_catch"},
         {cc::CcAttributeAlias, "alias"},
         {cc::CcAttributeWeak, "weak"},
         {cc::CcAttributeUsed, "used"},
         {cc::CcAttributeUnused, "unused"},
         {cc::CcAttributeNoreturn, "noreturn"},
         {cc::CcAttributeAlwaysInline, "always_inline"},
         {cc::CcAttributeNoinline, "noinline"},
         {cc::CcAttributeGnuInline, "gnu_inline"},
         {cc::CcAttributeTransparentUnion, "transparent_union"},
         {cc::CcAttributeVisibility, "visibility"},
         {cc::CcAttributeConstructor, "constructor"},
         {cc::CcAttributeDestructor, "destructor"},
         {cc::CcAttributeCountedBy, "counted_by"},
         {cc::CcAttributeVectorSize, "vector_size"},
         {cc::CcAttributeCold, "cold"},
         {cc::CcAttributeNonstring, "nonstring"},
         {cc::CcAttributeMayAlias, "may_alias"},
         {cc::CcAttributeWeakref, "weakref"},
         {cc::CcAttributeNoinstr, "no_instrument_function"},
         {cc::CcAttributeNodebug, "nodebug"},
         {cc::CcAttributeNoStackProtector, "no_stack_protector"},
         {cc::CcAttributeAddressSpace, "address_space"},
         {cc::CcAttributeNaked, "naked"},
         {cc::CcAttributeNocf, "nocf_check"},
         {cc::CcAttributeError, "error"},
         {cc::CcAttributeOverloadable, "overloadable"},
         {cc::CcAttributeEnableIf, "enable_if"},
         {cc::CcAttributePassObjectSize, "pass_object_size"},
         {cc::CcAttributeTlsModel, "tls_model"},
         {cc::CcAttributeExtVector, "ext_vector_type"},
         {cc::CcAttributeTarget, "target"},
         {cc::CcAttributePure, "pure"},
         {cc::CcAttributeConst, "const"},
         {cc::CcAttributeUnavailable, "unavailable"},
         {cc::CcAttributeReturnsTwice, "returns_twice"},
         {cc::CcAttributeDisableTailCalls, "disable_tail_calls"},
         {cc::CcAttributeNotTailCalled, "not_tail_called"},
         {cc::CcAttributeOptnone, "optnone"},
         {cc::CcAttributePreserveMost, "preserve_most"},
         {cc::CcAttributePreserveAll, "preserve_all"},
         {cc::CcAttributePreserveNone, "preserve_none"},
         {cc::CcAttributeGccStruct, "gcc_struct"},
         {cc::CcAttributeMsAbi, "ms_abi"},
         {cc::CcAttributeSysvAbi, "sysv_abi"},
         {cc::CcAttributeDllimport, "dllimport"},
         {cc::CcAttributeDllexport, "dllexport"},
         {cc::CcAttributeCdecl, "cdecl"},
         {cc::CcAttributeStdcall, "stdcall"},
         {cc::CcAttributeFastcall, "fastcall"},
         {cc::CcAttributeThiscall, "thiscall"},
         {cc::CcAttributeVectorcall, "vectorcall"},
         {cc::CcAttributePascal, "pascal"},
         {cc::CcAttributeRegcall, "regcall"},
         {cc::CcAttributeImportModule, "import_module"},
         {cc::CcAttributeImportName, "import_name"},
         {cc::CcAttributeExportName, "export_name"},
         {cc::CcAttributeMusttail, "musttail"},
         {cc::CcAttributeDeprecated, "deprecated"},
         {cc::CcAttributeWur, "warn_unused_result"},
         {cc::CcAttributeNodiscard, "nodiscard"},
         {cc::CcAttributeIfunc, "ifunc"},
         {cc::CcAttributeNonnull, "nonnull"},
         {cc::CcAttributeFormat, "format"},
         {cc::CcAttributeFormatArg, "format_arg"}});

static std::array<uint32_t *, CC_DIRECTORY_COUNT> attribute_directory;

void attribute_table_init()
{
    static bool done;

    if (std::atomic_ref(done).load(std::memory_order_acquire))
        return;
    for (int i = 1; i < cc::CcAttributeCount; i++) {
        char b[2][64];
        size_t l = strlen(cc::attribute_names[static_cast<size_t>(i)]);

        memset(b, 0, sizeof(b));
        memcpy(b[0], cc::attribute_names[static_cast<size_t>(i)], l);
        b[1][0] = b[1][1] = '_';
        memcpy(b[1] + 2, cc::attribute_names[static_cast<size_t>(i)], l);
        b[1][l + 2] = b[1][l + 3] = '_';
        for (int k = 0; k < 2; k++) {
            size_t selected = 0;
            if (k) {
                selected = l + 4;
            } else {
                selected = l;
            }
            uint32_t id = port::intern_copy(b[k], selected);

            if (!cc::attribute_directory[id >> CC_DIRECTORY_BITS])
                cc::attribute_directory[id >> CC_DIRECTORY_BITS] =
                    static_cast<uint32_t *>(common::allocated(
                        calloc(CC_DIRECTORY_PAGE, sizeof(uint32_t))));
            cc::attribute_directory[id >> CC_DIRECTORY_BITS]
                                   [id & (CC_DIRECTORY_PAGE - 1)] =
                                       static_cast<uint32_t>(i);
        }
    }
    std::atomic_ref(done).store(true, std::memory_order_release);
}

static int attribute_lookup(uint32_t id)
{
    uint32_t *pg = cc::attribute_directory[id >> CC_DIRECTORY_BITS];

    if (pg) {
        return static_cast<int>(pg[id & (CC_DIRECTORY_PAGE - 1)]);
    }
    return 0;
}

uint32_t token_skip_balanced(cc::Context *c)
{
    int depth = 0;
    uint32_t last = 0;

    do { /* (...), [...] or {...} (an initializer's braces) */
        int k = cc::tok(c)->kind;

        last = cc::tok(c)->loc;
        if (k == lex::LexTokenLeftParen || k == lex::LexTokenLeftSquare ||
            k == lex::LexTokenLeftBrace)
            depth++;
        else if (k == lex::LexTokenRightParen ||
                 k == lex::LexTokenRightSquare || k == lex::LexTokenRightBrace)
            depth--;
        else if (cc::token_is(c, lex::LexTokenEof))
            cc::report_fatal(c, cc::tok(c)->loc,
                             "unexpected end of file in attribute");
        cc::next(c);
    } while (depth > 0);
    return last;
}

/* a string literal argument; attr: the attribute's name (0: none).  On an error the
   argument is skipped up to its ')', so the caller's cc_token_expect() does not report again */
uint32_t attribute_string_parse(cc::Context *c, uint32_t attr)
{
    uint32_t n = 0;

    if (!cc::token_kind_is_string(cc::tok(c)->kind)) {
        if (attr) {
            int l = 0;
            const char *s = cc::identifier_name(
                attr, &l); /* as written: clang keeps '__alias__' */

            cc::report_error(
                c, cc::tok(c)->loc,
                "expected string literal as argument of '%.*s' attribute", l,
                s);
            for (int d = 0; !cc::token_is(c, lex::LexTokenEof) &&
                            !cc::token_is(c, lex::LexTokenSemicolon) &&
                            (d || !cc::token_is(c, lex::LexTokenRightParen));
                 cc::next(c))
                d += cc::token_is(c, lex::LexTokenLeftParen) -
                     cc::token_is(c, lex::LexTokenRightParen);
        } else {
            cc::report_error(c, cc::tok(c)->loc, "expected string literal");
        }
        return 0;
    }
    n = cc::literal_string_parse(c);
    return cc::node_at(c, n)->a + 1;
}

/* TODO: #2215 the complex and wide floating modes (DC, TC, TF ...) are ignored */
int attribute_mode_kind(cc::Context *c, uint32_t id, bool sgn)
{
    int l = 0;
    const char *s = cc::identifier_name(id, &l);
    std::array<char, 16> b = {0};

    if (l > 2 && s[0] == '_' && s[1] == '_')
        s += 2, l -= 4;
    if (l <= 0 || l >= 15)
        return 0;
    memcpy(b.data(), s, static_cast<size_t>(l));
    (void)c;
    if (!strcmp(b.data(), "SF"))
        return cc::AstTypeFloat;
    if (!strcmp(b.data(), "DF"))
        return cc::AstTypeDouble;
    if (!strcmp(b.data(), "QI")) {
        if (sgn) {
            return cc::AstTypeSignedChar;
        }
        return cc::AstTypeUnsignedChar;
    }
    if (!strcmp(b.data(), "HI")) {
        if (sgn) {
            return cc::AstTypeShort;
        }
        return cc::AstTypeUnsignedShort;
    }
    if (!strcmp(b.data(), "SI")) {
        if (sgn) {
            return cc::AstTypeInt;
        }
        return cc::AstTypeUnsignedInt;
    }
    if (!strcmp(b.data(), "DI"))
        return cc::integer_64_kind(c, !sgn);
    if (!strcmp(b.data(), "word") || !strcmp(b.data(), "pointer"))
        return cc::integer_pointer_kind(c, !sgn); /* the pointer's width */
    if (!strcmp(b.data(), "TI")) {
        if (sgn) {
            return cc::AstTypeInt128;
        }
        return cc::AstTypeUint128;
    }
    return 0;
}

/* the name tables are bisected: each sorted by name, no name twice */
constexpr std::string_view attribute_row_name(const char *row)
{
    return row;
}

constexpr std::string_view attribute_row_name(const cc::KnownAttribute &row)
{
    return row.name;
}

template <typename Row, size_t N>
constexpr bool attribute_names_sorted(const std::array<Row, N> &table)
{
    for (size_t i = 1; i < N; i++)
        if (!(attribute_row_name(table[i - 1]) < attribute_row_name(table[i])))
            return false;
    return true;
}
static_assert(attribute_names_sorted(cc::attribute_gnu_names));
static_assert(attribute_names_sorted(cc::attribute_c_names));
static_assert(attribute_names_sorted(cc::attribute_gnu_x86_names));
static_assert(attribute_names_sorted(cc::attribute_c_x86_names));
static_assert(attribute_names_sorted(cc::attribute_gnu_win64_names));
static_assert(attribute_names_sorted(cc::attribute_c_win64_names));
static_assert(attribute_names_sorted(cc::attribute_gnu_wasm_names));
static_assert(attribute_names_sorted(cc::attribute_c_wasm_names));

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
    int bit = 1 << c->o->target;
    size_t lo = 0, hi = cc::attribute_c_names.size();
    if (scope < 0)
        hi = cc::attribute_gnu_names.size();
    std::array<char, 160> k;

    cc::attribute_name_normalize(&s, &n);
    if (scope >= 0) {
        int l = snprintf(k.data(), sizeof(k), "%s%.*s",
                         cc::attribute_scopes[static_cast<size_t>(scope)],
                         static_cast<int>(n), s);

        if (l < 0 || static_cast<size_t>(l) >= sizeof(k))
            return false;
        if (cc::target_is_wasm(c))
            return cc::attribute_x86_is_known(cc::attribute_c_wasm_names.data(),
                                              cc::attribute_c_wasm_names.size(),
                                              k.data(), static_cast<size_t>(l));
        if (cc::target_is_windows(c))
            return cc::attribute_x86_is_known(
                cc::attribute_c_win64_names.data(),
                cc::attribute_c_win64_names.size(), k.data(),
                static_cast<size_t>(l));
        if (cc::target_is_x86_64(c))
            return cc::attribute_x86_is_known(cc::attribute_c_x86_names.data(),
                                              cc::attribute_c_x86_names.size(),
                                              k.data(), static_cast<size_t>(l));
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            int r = strcmp(cc::attribute_c_names[mid].name, k.data());

            if (!r)
                return cc::attribute_c_names[mid].on & bit;
            if (r < 0)
                lo = mid + 1;
            else
                hi = mid;
        }
        return false;
    }
    if (cc::target_is_wasm(c))
        return cc::attribute_x86_is_known(cc::attribute_gnu_wasm_names.data(),
                                          cc::attribute_gnu_wasm_names.size(),
                                          s, n);
    if (cc::target_is_windows(c))
        return cc::attribute_x86_is_known(cc::attribute_gnu_win64_names.data(),
                                          cc::attribute_gnu_win64_names.size(),
                                          s, n);
    if (cc::target_is_x86_64(c))
        return cc::attribute_x86_is_known(cc::attribute_gnu_x86_names.data(),
                                          cc::attribute_gnu_x86_names.size(), s,
                                          n);
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strncmp(cc::attribute_gnu_names[mid].name, s, n);

        if (!r && cc::attribute_gnu_names[mid].name[n])
            r = 1;
        if (!r)
            return cc::attribute_gnu_names[mid].on & bit;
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

            common::keep_min(v, row[j - 1] + 1);
            common::keep_min(v, old + 1);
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
    unsigned max = 0, best = 0;
    const char *bn = nullptr;

    cc::attribute_name_normalize(&s, &n);
    max = static_cast<unsigned>(n + 2) / 3, best = max + 1;
    for (const auto *cc_attribute_spelling : cc::attribute_spellings) {
        size_t cn = strlen(cc_attribute_spelling),
               ld = cn > n ? cn - n : n - cn;
        unsigned d = 0;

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
VNOINLINE void attribute_list_parse_slow(cc::Context *c, Attrs *a)
{
    for (;;) {
        bool std = cc::token_at_standard_attribute(c);
        int close = 0;
        if (std) {
            close = lex::LexTokenRightSquare;
        } else {
            close = lex::LexTokenRightParen;
        }
        const char *cs = nullptr;
        if (std) {
            cs = "']'";
        } else {
            cs = "')'";
        }

        if (!std && !cc::token_is_keyword(c, cc::KW___attribute__) &&
            !cc::token_is_keyword(c, cc::KW___attribute))
            break;
        bool srcbr =
            std && !(cc::tok(c)->flags &
                     pp::PpTokenFlagFromMacro); /* [[ written in the source */

        cc::next(c);
        if (std) {
            cc::next(c);
        } else {
            cc::token_expect(c, lex::LexTokenLeftParen, "'('");
            cc::token_expect(c, lex::LexTokenLeftParen, "'('");
        }
        while (!cc::token_is(c, close)) {
            pp::Ptok *t = cc::tok(c);
            int an = 0,
                scope =
                    std ? 0
                        : -1; /* cc_attribute_scopes index; -1: GNU syntax */
            uint32_t loc = t->loc, sloc = t->loc, sid = 0, aid = 0;

            if (cc::token_accept(c, lex::LexTokenComma))
                continue;
            if (std && t->kind == lex::LexTokenNumber && t->len == 1 &&
                t->s[0] == '1' && (t->flags & pp::PpTokenFlagFromMacro) &&
                cc::token_peek(c, 1)->kind == lex::LexTokenColonColon &&
                srcbr && pp::location_spells(c->p, loc, "__clang__", 9)) {
                /* [[__clang__::x]] as written (not through a macro): clang warns and takes it as clang:: */
                diag::Span r = {.b = loc, .e = pp::token_end_find(c->p, loc)};
                diag::Fixit fx = {
                    .b = loc,
                    .e = pp::token_end_find(c->p, loc),
                    .s = "_Clang",
                    .app = diag::ApplicabilityOfName}; /* (__clang__ itself) */

                diag::Info d = {.what = "warning",
                                .loc = loc,
                                .r = &r,
                                .nr = 1,
                                .fx = &fx,
                                .nfx = 1,
                                .ms = "1",
                                .mlen = 1}; /* the note at the macro's body */

                diag::warning_report(
                    pp::diagnostics(c->p), "ignored-attributes", true, nullptr,
                    &d,
                    "'__clang__' is a predefined macro name, not an attribute "
                    "scope specifier; did you mean '_Clang' instead?");
                t->kind = lex::LexTokenIdentifier,
                t->id = port::intern_cstr("_Clang");
            }
            if (t->kind != lex::LexTokenIdentifier &&
                !(std && cc::token_keyword(t)))
                cc::token_expect(c, close, cs); /* clang: expected ']' or ')' */
            if (std && cc::token_peek(c, 1)->kind == lex::LexTokenColonColon) {
                /* vendor::name: gnu and clang name GNU attributes, others are ignored */
                const port::Vident *ns = &port::intern_ents[t->id];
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
                if (t->kind != lex::LexTokenIdentifier && !cc::token_keyword(t))
                    cc::report_fatal(c, loc, "expected attribute name");
                if (!gnu) { /* other vendors: ignored, with clang's warning */
                    uint32_t end = t->loc;
                    const port::Vident *sn = &port::intern_ents[sid],
                                       *nm = &port::intern_ents[t->id];

                    cc::next(c);
                    if (cc::token_is(c, lex::LexTokenLeftParen))
                        end = cc::token_skip_balanced(c);
                    {
                        diag::Span r = {.b = sloc,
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
            /* cl's __declspec(align(N)) is __attribute__((aligned(N))) (predef.cpp's __declspec macro passes the name on) */
            if (!an && c->o->microsoft_abi && port::intern_ents[aid].len == 5 &&
                !memcmp(port::intern_ents[aid].s, "align", 5))
                an = cc::CcAttributeAligned;
            if (!an && cc::token_keyword(t) == cc::KW_const)
                an = cc::CcAttributeNone;
            const uint32_t tid =
                t->id; /* t is the queue head: stale after next() */

            if (an >= cc::CcAttributeGccStruct &&
                !cc::attribute_is_known(c, scope, port::intern_ents[tid].s,
                                        port::intern_ents[tid].len))
                an = cc::
                    CcAttributeNone; /* (dllimport on Linux, ms_abi on arm64: clang's unknown attribute) */
            cc::next(c);
            switch (an) {
            case cc::CcAttributeAligned:
                if (cc::token_accept(c, lex::LexTokenLeftParen)) {
                    I128 v = 0;

                    cc::constant_expression_parse(c, &v, nullptr);
                    cc::token_expect(c, lex::LexTokenRightParen, "')'");
                    if (v <= 0 || common::popcount128(
                                      static_cast<common::UInt128>(v)) != 1)
                        cc::report_error(
                            c, loc, "requested alignment is not a power of 2");
                    else if (static_cast<uint32_t>(v) > a->aligned)
                        a->aligned = static_cast<uint32_t>(v);
                } else if (16 > a->aligned) {
                    a->aligned = 16;
                }
                continue;
            case cc::CcAttributeTarget: {
                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                uint32_t ts = cc::attribute_string_parse(c, aid);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                cc::x86_target_attribute_parse(c, a, ts, loc);
                continue;
            }
            case cc::CcAttributeIfunc:
                if (c->o->target ==
                    pp::PpDarwin) /* (its alias would be the resolver) */
                    cc::report_error(c, loc,
                                     "attribute 'ifunc' is not supported for "
                                     "this target");
                a->ifunc = 1;
                an = cc::CcAttributeAlias;
                [[fallthrough]];
            case cc::CcAttributeSection:
            case cc::CcAttributeAlias:
            case cc::CcAttributeVisibility:
            case cc::CcAttributeImportModule:
            case cc::CcAttributeImportName:
            case cc::CcAttributeExportName:
                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                {
                    uint32_t sloc2 = cc::tok(c)->loc;
                    uint32_t s = cc::attribute_string_parse(c, aid);

                    if (an == cc::CcAttributeSection &&
                        c->o->target == pp::PpDarwin && s &&
                        !strchr(c->strs[s - 1].s, ','))
                        cc::report_error(
                            c, sloc2,
                            "argument to 'section' attribute is not valid for "
                            "this target: "
                            "mach-o section specifier requires a segment and "
                            "section separated by a comma");
                    if (an == cc::CcAttributeSection)
                        a->section = s;
                    else if (an == cc::CcAttributeAlias)
                        a->alias = s;
                    else if (an == cc::CcAttributeImportModule)
                        a->import_module = s;
                    else if (an == cc::CcAttributeImportName)
                        a->import_name = s;
                    else if (an == cc::CcAttributeExportName) {
                        a->export_name = s;
                        a->used = 1; /* (as clang) */
                    } else
                        a->visibility = s;
                }
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case cc::CcAttributeTlsModel: {
                if (!cc::token_accept(c, lex::LexTokenLeftParen)) {
                    cc::report_error(
                        c, loc, "'tls_model' attribute takes one argument");
                    continue;
                }
                uint32_t argloc = cc::tok(c)->loc, si = 0;
                bool empty = cc::token_is(c, lex::LexTokenRightParen);

                if (!empty)
                    si = cc::attribute_string_parse(c, aid);
                if (empty || cc::token_is(c, lex::LexTokenComma)) {
                    cc::report_error(
                        c, loc, "'tls_model' attribute takes one argument");
                    while (!cc::token_is(c, lex::LexTokenRightParen) &&
                           !cc::token_is(c, lex::LexTokenEof) &&
                           !cc::token_is(c, lex::LexTokenSemicolon)) {
                        if (cc::token_is(c, lex::LexTokenLeftParen))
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
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            }
            case cc::CcAttributeMode:
                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                if (cc::token_is(c, lex::LexTokenIdentifier))
                    a->mode = cc::tok(c)->id;
                cc::next(c);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case cc::CcAttributeCleanup:
                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                if (cc::token_is(c, lex::LexTokenIdentifier)) {
                    uint32_t s = cc::symbol_lookup(c, cc::tok(c)->id);

                    if (!s || c->syms[s].kind != cc::AstSymbolFunction)
                        cc::report_error(
                            c, cc::tok(c)->loc,
                            "'cleanup' argument is not a function");
                    a->cleanup = s;
                    cc::ast_builder_exceptions_ready(c, false);
                    if (s)
                        c->syms[s].flags |=
                            cc::AstSymbolFlagReferenced | cc::AstSymbolFlagUsed;
                }
                cc::next(c);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case cc::CcAttributeVccCatch: {
                /* vcc_catch(exception, type, &&label, ...): a try block's catch scope (doc/PLAN-vir-eh.md E3), the
                   test hook for ast_builder_try: the scope of the variable this is on; an unwinding exception
                   whose type matches `type` (a _ZTI symbol, 0: any) continues at the label with the exception
                   pointer stored in the variable `exception` (void *) */
                std::array<uint32_t, 1 + 2 * 16> items;
                uint32_t n = 0;

                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                items[n++] = cc::symbol_lookup(c, cc::tok(c)->id);
                cc::next(c);
                while (cc::token_accept(c, lex::LexTokenComma) &&
                       n + 2 <= 1 + 2 * 16) {
                    uint32_t ty = 0;

                    if (cc::token_is(c, lex::LexTokenIdentifier))
                        ty = cc::symbol_lookup(c, cc::tok(c)->id);
                    cc::next(c);
                    cc::token_expect(c, lex::LexTokenComma, "','");
                    cc::token_expect(c, lex::LexTokenAmpersandAmpersand,
                                     "'&&'");
                    items[n++] = ty;
                    items[n++] =
                        cc::label_reference(c, cc::tok(c)->id, cc::tok(c)->loc);
                    cc::next(c);
                }
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                a->catch_list = cc::ast_builder_list(c, items.data(), n);
                a->catch_count = (n - 1) / 2;
                a->cleanup = items[0];
                c->syms[items[0]].flags |= cc::
                    AstSymbolFlagAddressTaken; /* (the landing pad stores it) */
                cc::ast_builder_exceptions_ready(c, true);
                continue;
            }
            case cc::CcAttributeCountedBy:
                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                if (cc::token_is(c, lex::LexTokenIdentifier))
                    a->counted_by = cc::tok(c)->id;
                cc::next(c);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case cc::CcAttributeMusttail:
                if (scope == 1) { /* gnu::musttail: unknown to clang */
                    cc::report_warning(c, "unknown-attributes", true, nullptr,
                                       loc, nullptr, 0, nullptr, 0,
                                       "unknown attribute 'gnu::musttail' "
                                       "ignored");
                    break;
                }
                if (cc::token_is(c, lex::LexTokenLeftParen)) {
                    cc::report_error(c, loc,
                                     "'musttail' attribute takes no arguments");
                    cc::token_skip_balanced(c);
                }
                a->musttail = loc;
                continue;
            case cc::CcAttributePure:
            case cc::CcAttributeConst: /* (-Wunused-value: a discarded call) */
            {
                if (an == cc::CcAttributePure) {
                    a->pure = 1;
                } else {
                    a->pure = 2;
                }
            } break;
            case cc::CcAttributeAddressSpace: {
                I128 space = 0;

                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                cc::constant_expression_parse(c, &space, nullptr);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                /* x86's segments (%gs, %fs, %ss) and pointer sizes: another access,
                   not one to drop; any other number is as no attribute */
                if (cc::target_is_x86_64(c) &&
                    ((space >= 256 && space <= 258) ||
                     (space >= 270 && space <= 272)))
                    cc::report_error(c, loc,
                                     "address space %d is not supported yet",
                                     static_cast<int>(space));
                continue;
            }
            case cc::CcAttributeVectorSize: {
                I128 v = 0;

                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                cc::constant_expression_parse(c, &v, nullptr);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                if (v <= 0 || !std::has_single_bit(static_cast<uint64_t>(v)) ||
                    v > 1024)
                    cc::report_error(c, loc, "invalid vector size");
                else
                    a->vecsize = static_cast<uint32_t>(v);
                continue;
            }
            case cc::
                CcAttributeDeprecated: /* deprecated or deprecated("msg"[, "replacement"]) */
            case cc::
                CcAttributeUnavailable: /* unavailable or unavailable("msg") */
                a->depr = loc, a->deprmsg = 0,
                a->unavail = an == cc::CcAttributeUnavailable;
                if (cc::token_is(c, lex::LexTokenLeftParen) &&
                    cc::token_kind_is_string(cc::token_peek(c, 1)->kind)) {
                    cc::next(c);
                    a->deprmsg = cc::attribute_string_parse(c, aid);
                    if (cc::token_accept(c, lex::LexTokenComma) &&
                        cc::token_kind_is_string(cc::tok(c)->kind))
                        cc::attribute_string_parse(
                            c, aid); /* (the replacement, for a fix-it) */
                    cc::token_expect(c, lex::LexTokenRightParen, "')'");
                }
                break;
            case cc::CcAttributeWur:
                a->wur = 1;
                break;
            case cc::CcAttributeNonnull: /* nonnull or nonnull(i, ...) */
                if (!cc::token_accept(c, lex::LexTokenLeftParen)) {
                    a->nonnull |= 1;
                    continue;
                }
                if (cc::token_accept(c, lex::LexTokenRightParen)) {
                    a->nonnull |= 1;
                    continue;
                }
                for (;;) {
                    I128 v = 0;

                    cc::constant_expression_parse(c, &v, nullptr);
                    if (v >= 1 && v <= 31)
                        a->nonnull |= 1u << static_cast<int>(v);
                    if (!cc::token_accept(c, lex::LexTokenComma))
                        break;
                }
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case cc::
                CcAttributeFormatArg: { /* format_arg(i): the call returns its i-th argument's format */
                I128 v = 0;

                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                cc::constant_expression_parse(c, &v, nullptr);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                if (v >= 1 && v <= 255) {
                    a->fmtarg = static_cast<uint8_t>(v);
                } else {
                    a->fmtarg = 0;
                }
                continue;
            }
            case cc::
                CcAttributeFormat: { /* format(archetype, fmt, first): printf checked by -Wformat */
                uint32_t arch = 0;
                I128 fi = 0, fa = 0;

                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                if (cc::token_is(c, lex::LexTokenIdentifier)) {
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
                if (cc::token_accept(c, lex::LexTokenComma)) {
                    cc::constant_expression_parse(c, &fi, nullptr);
                    if (cc::token_accept(c, lex::LexTokenComma))
                        cc::constant_expression_parse(c, &fa, nullptr);
                }
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                if (arch && fi >= 1 && fi <= 255 && fa >= 0 && fa <= 255) {
                    a->fmt = arch << 16 | static_cast<uint32_t>(fi) << 8 |
                             static_cast<uint32_t>(fa);
                } else {
                    a->fmt = 0;
                }
                continue;
            }
            case cc::CcAttributeNodiscard:
                a->wur = 2;
                break;
            case cc::
                CcAttributeExtVector: { /* ext_vector_type(AST_NODE): AST_NODE elements (typedefs only) */
                I128 v = 0;

                cc::token_expect(c, lex::LexTokenLeftParen, "'('");
                cc::constant_expression_parse(c, &v, nullptr);
                cc::token_expect(c, lex::LexTokenRightParen, "')'");
                if (v <= 0 || v > 4096)
                    cc::report_error(c, loc, "invalid vector size");
                else
                    a->extvec = static_cast<uint32_t>(v);
                continue;
            }
            case cc::CcAttributeMsStruct:
            case cc::CcAttributeGccStruct:
                if (an == cc::CcAttributeMsStruct ? a->gcc_struct
                                                  : a->ms_struct) {
                    cc::report_error(
                        c, loc, "'%s' and '%s' attributes are not compatible",
                        an == cc::CcAttributeMsStruct ? "ms_struct"
                                                      : "gcc_struct",
                        an == cc::CcAttributeMsStruct ? "gcc_struct"
                                                      : "ms_struct");
                    cc::report_note(c,
                                    an == cc::CcAttributeMsStruct
                                        ? a->gcc_struct
                                        : a->ms_struct,
                                    "conflicting attribute is here");
                } else if (an == cc::CcAttributeMsStruct) {
                    a->ms_struct = loc;
                } else {
                    a->gcc_struct = loc;
                }
                break;
            case cc::CcAttributeMsAbi:
            case cc::CcAttributeSysvAbi:
                a->fnabi = an == cc::CcAttributeMsAbi ? cc::CcFnabiMs
                                                      : cc::CcFnabiSysv,
                a->fnabi_loc = loc;
                break;
            case cc::CcAttributeDllimport:
                if (a->dll != cc::CcDllexport)
                    a->dll = cc::CcDllimport;
                break; /* (dllexport wins, as clang) */
            case cc::CcAttributeDllexport:
                a->dll = cc::CcDllexport;
                break;
            case cc::CcAttributeStdcall:
            case cc::CcAttributeFastcall:
            case cc::CcAttributeThiscall:
            case cc::CcAttributePascal:
                /* x86-64: 32-bit conventions; Windows ignores all but pascal silently (clang) */
                if (an == cc::CcAttributePascal || !cc::target_is_windows(c)) {
                    const port::Vident *nm = &port::intern_ents[tid];
                    diag::Span r = {.b = loc,
                                    .e = pp::token_end_find(c->p, loc)};

                    cc::report_warning(c, "ignored-attributes", true, nullptr,
                                       loc, &r, 1, nullptr, 0,
                                       "'%.*s' calling convention is not "
                                       "supported for this target",
                                       static_cast<int>(nm->len), nm->s);
                }
                break;
            case cc::CcAttributeCdecl:
            case cc::CcAttributeVectorcall:
            case cc::CcAttributeRegcall:
                break; /* x86-64: the target's own convention */
            case cc::CcAttributePacked:
                a->packed = 1;
                break;
            case cc::CcAttributeWeak:
                a->weak = 1;
                break;
            case cc::CcAttributeUsed:
                a->used = 1;
                a->flags |= CcAttributeFlagUsed;
                break;
            case cc::CcAttributeUnused:
                a->unused = 1;
                break;
            case cc::CcAttributeNoreturn:
                a->noreturn = 1;
                break;
            case cc::CcAttributeAlwaysInline:
                a->always_inline = 1;
                break;
            case cc::CcAttributeInterrupt:
                a->interrupt = 1;
                a->noinline = 1;
                break;
            case cc::CcAttributeNoinline:
                a->noinline = 1;
                break;
            case cc::CcAttributePreserveMost:
            case cc::CcAttributePreserveAll:
                if (cc::target_is_windows(c)) {
                    cc::report_error(
                        c, loc, "'%s' is not supported for this target",
                        cc::attribute_names[static_cast<size_t>(an)]);
                } else if (an == cc::CcAttributePreserveAll) {
                    a->preserve = AstPreserveAll;
                } else if (a->preserve != AstPreserveAll) {
                    a->preserve = AstPreserveMost;
                }
                break;
            case cc::CcAttributePreserveNone:
                /* its arguments travel in other registers: a call or a
                   definition compiled as the C convention's is wrong */
                cc::report_error(c, loc, "'preserve_none' is not supported");
                break;
            case cc::CcAttributeNoinstr:
                a->noinstr = 1;
                break;
            case cc::CcAttributeNodebug:
                a->flags |= CcAttributeFlagNodebug;
                break;
            case cc::CcAttributeNoStackProtector:
                a->flags |= CcAttributeFlagNoStackProtector;
                break;
            case cc::CcAttributeReturnsTwice:
                a->flags |= CcAttributeFlagTailReturnsTwice;
                break;
            case cc::CcAttributeDisableTailCalls:
                a->flags |= CcAttributeFlagTailDisable;
                break;
            case cc::CcAttributeNotTailCalled:
                a->flags |= CcAttributeFlagTailNotCalled;
                break;
            case cc::CcAttributeOptnone:
                a->flags |= CcAttributeFlagOptnone;
                break;
            case cc::CcAttributeNaked: /* (clang inlines none either) */
                a->flags |= CcAttributeFlagNaked;
                a->noinline = 1;
                break;
            case cc::CcAttributeOverloadable:
                a->overloadable = 1;
                break;
            case cc::
                CcAttributePassObjectSize: /* as enable_if for ranking: glibc's fortify wrappers have precedence */
            case cc::
                CcAttributeEnableIf: /* its arguments are skipped below; only the count ranks overloads */
                if (a->enable_if < 255)
                    a->enable_if++;
                break;
            case cc::CcAttributeGnuInline:
                a->gnu_inline = 1;
                break;
            case cc::CcAttributeTransparentUnion:
                a->transparent = 1;
                break;
            case cc::CcAttributeConstructor:
            case cc::CcAttributeDestructor:
                if (an == cc::CcAttributeConstructor)
                    a->constructor = 1;
                else
                    a->destructor = 1;
                if (cc::token_is(c, lex::LexTokenLeftParen)) {
                    /* the priority: lower runs first */
                    I128 v = 0;

                    cc::next(c);
                    cc::constant_expression_parse(c, &v, nullptr);
                    cc::token_expect(c, lex::LexTokenRightParen, "')'");
                    if (v < 0 || v > 65535)
                        cc::report_error(c, loc, "'%s' priority out of range",
                                         an == cc::CcAttributeConstructor
                                             ? "constructor"
                                             : "destructor");
                    else
                        a->prio = static_cast<uint16_t>(v);
                }
                continue;
            case cc::CcAttributeCold:
                a->cold = 1;
                break;
            case cc::CcAttributeNonstring:
                a->nonstring = 1;
                break;
            case cc::CcAttributeMayAlias:
                a->may_alias = 1;
                c->may_alias_count++;
                break;
            case cc::
                CcAttributeError: /* a call left after folding is a build error */
                a->error_fn = 1;
                if (cc::token_is(c, lex::LexTokenLeftParen) &&
                    cc::token_kind_is_string(cc::token_peek(c, 1)->kind)) {
                    cc::next(c);
                    a->errmsg = cc::attribute_string_parse(c, aid);
                    cc::token_expect(c, lex::LexTokenRightParen, "')'");
                }
                break;
            default:
                break;
            }
            {
                uint32_t end = loc;
                const port::Vident *nm = &port::intern_ents[tid];

                if (cc::token_is(c, lex::LexTokenLeftParen))
                    end = cc::token_skip_balanced(c);
                if (an == cc::CcAttributeNone &&
                    !cc::attribute_is_known(c, scope, nm->s, nm->len)) {
                    /* [[gnu::x]]: from the scope, printed as gnu:: (also for __gnu__::) */
                    const char *sp = nullptr;
                    if (scope > 0) {
                        sp = cc::attribute_scopes[static_cast<size_t>(scope)];
                    } else {
                        sp = "";
                    }
                    diag::Span r = {.b = sloc,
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
                        diag::Fixit fx = {.b = sloc,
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
static_assert(offsetof(Attrs, packed) % sizeof(uint32_t) == 0 &&
                  offsetof(Attrs, noinstr) == offsetof(Attrs, packed) + 17 &&
                  offsetof(Attrs, pure) == offsetof(Attrs, noinstr) + 1 &&
                  offsetof(Attrs, unavail) == offsetof(Attrs, pure) + 1,
              "attrs layout");

void attribute_merge(Attrs *to, const Attrs *from)
{
    if (cc::attribute_is_empty(from))
        return;
    if (from->x86_target)
        to->x86_features = from->x86_features, to->x86_target = 1;
    common::keep_max(to->aligned, from->aligned);
    if (from->interrupt)
        to->interrupt = from->interrupt;
    common::keep_max(to->preserve, from->preserve);
    if (from->ms_struct)
        to->ms_struct = from->ms_struct;
    if (from->gcc_struct)
        to->gcc_struct = from->gcc_struct;
    if (from->fnabi)
        to->fnabi = from->fnabi, to->fnabi_loc = from->fnabi_loc;
    common::keep_max(to->dll, from->dll);
    if (from->section)
        to->section = from->section;
    if (from->alias)
        to->alias = from->alias;
    if (from->import_module)
        to->import_module = from->import_module;
    if (from->import_name)
        to->import_name = from->import_name;
    if (from->export_name)
        to->export_name = from->export_name;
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
    to->enable_if =
        static_cast<uint8_t>(std::min(255, to->enable_if + from->enable_if));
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
        uint64_t a = 0, b = 0;

        memcpy(&a, t, 8), memcpy(&b, f, 8), a |= b, memcpy(t, &a, 8);
        memcpy(&a, t + 8, 8), memcpy(&b, f + 8, 8), a |= b,
            memcpy(t + 8, &a, 8);
        t[16] |= f[16], t[17] |= f[17];
    }
}

/* GNU asm("label") after a declarator: the location of the label's string,
   0 none */
uint32_t asm_label_parse(cc::Context *c, Attrs *a)
{
    int kw = cc::token_keyword(cc::tok(c));

    if (kw != cc::KW_asm && kw != cc::KW___asm__ && kw != cc::KW___asm)
        return 0;
    if (kw == cc::KW_asm)
        cc::report_extension(cc::at_token(c, "asm"), "language-extension-token",
                             cc::warning_group_pedantic, cc::tok(c)->loc,
                             "extension used");
    cc::next(c);
    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    uint32_t loc = cc::tok(c)->loc;

    /* clang: the label is an ordinary string literal, and not an empty one */
    bool wide = cc::token_kind_is_string(cc::tok(c)->kind) &&
                cc::tok(c)->kind != lex::LexTokenString;
    a->asmname = cc::attribute_string_parse(c, 0);
    if (wide)
        cc::report_error(c, loc, "cannot use wide string literal in 'asm'");
    else if (a->asmname && !*c->strs[a->asmname - 1].s)
        cc::report_error(c, loc, "cannot use an empty string literal in 'asm'");
    cc::token_expect(c, lex::LexTokenRightParen, "')'");
    return loc;
}

} // namespace cc

} // extern "C++"
