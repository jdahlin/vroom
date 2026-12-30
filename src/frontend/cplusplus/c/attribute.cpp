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
#include "arch/wasm/features.h"
#include "common/attributes.h"
#include "frontend/edit-distance.h"
#include "frontend/attribute-names.h"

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
    common::indexed_table<const char *, CcAttributeCount>(
        {{CcAttributeInterrupt, "interrupt"},
         {CcAttributeMsStruct, "ms_struct"},
         {CcAttributeAligned, "aligned"},
         {CcAttributePacked, "packed"},
         {CcAttributeSection, "section"},
         {CcAttributeMode, "mode"},
         {CcAttributeCleanup, "cleanup"},
         {CcAttributeVccCatch, "vcc_catch"},
         {CcAttributeAlias, "alias"},
         {CcAttributeWeak, "weak"},
         {CcAttributeUsed, "used"},
         {CcAttributeUnused, "unused"},
         {CcAttributeNoreturn, "noreturn"},
         {CcAttributeAlwaysInline, "always_inline"},
         {CcAttributeNoinline, "noinline"},
         {CcAttributeGnuInline, "gnu_inline"},
         {CcAttributeTransparentUnion, "transparent_union"},
         {CcAttributeVisibility, "visibility"},
         {CcAttributeConstructor, "constructor"},
         {CcAttributeDestructor, "destructor"},
         {CcAttributeCountedBy, "counted_by"},
         {CcAttributeVectorSize, "vector_size"},
         {CcAttributeCold, "cold"},
         {CcAttributeNonstring, "nonstring"},
         {CcAttributeMayAlias, "may_alias"},
         {CcAttributeWeakref, "weakref"},
         {CcAttributeNoinstr, "no_instrument_function"},
         {CcAttributeNodebug, "nodebug"},
         {CcAttributeNoStackProtector, "no_stack_protector"},
         {CcAttributeAddressSpace, "address_space"},
         {CcAttributeNaked, "naked"},
         {CcAttributeNocf, "nocf_check"},
         {CcAttributeError, "error"},
         {CcAttributeOverloadable, "overloadable"},
         {CcAttributeEnableIf, "enable_if"},
         {CcAttributePassObjectSize, "pass_object_size"},
         {CcAttributeTlsModel, "tls_model"},
         {CcAttributeExtVector, "ext_vector_type"},
         {CcAttributeTarget, "target"},
         {CcAttributePure, "pure"},
         {CcAttributeConst, "const"},
         {CcAttributeUnavailable, "unavailable"},
         {CcAttributeReturnsTwice, "returns_twice"},
         {CcAttributeDisableTailCalls, "disable_tail_calls"},
         {CcAttributeNotTailCalled, "not_tail_called"},
         {CcAttributeOptnone, "optnone"},
         {CcAttributePreserveMost, "preserve_most"},
         {CcAttributePreserveAll, "preserve_all"},
         {CcAttributePreserveNone, "preserve_none"},
         {CcAttributeGccStruct, "gcc_struct"},
         {CcAttributeMsAbi, "ms_abi"},
         {CcAttributeSysvAbi, "sysv_abi"},
         {CcAttributeDllimport, "dllimport"},
         {CcAttributeDllexport, "dllexport"},
         {CcAttributeCdecl, "cdecl"},
         {CcAttributeStdcall, "stdcall"},
         {CcAttributeFastcall, "fastcall"},
         {CcAttributeThiscall, "thiscall"},
         {CcAttributeVectorcall, "vectorcall"},
         {CcAttributePascal, "pascal"},
         {CcAttributeRegcall, "regcall"},
         {CcAttributeImportModule, "import_module"},
         {CcAttributeImportName, "import_name"},
         {CcAttributeExportName, "export_name"},
         {CcAttributeMusttail, "musttail"},
         {CcAttributeDeprecated, "deprecated"},
         {CcAttributeWur, "warn_unused_result"},
         {CcAttributeNodiscard, "nodiscard"},
         {CcAttributeIfunc, "ifunc"},
         {CcAttributeNonnull, "nonnull"},
         {CcAttributeFormat, "format"},
         {CcAttributeFormatArg, "format_arg"}});

static std::array<uint32_t *, CC_DIRECTORY_COUNT> attribute_directory;

void attribute_table_init()
{
    static bool done;

    if (std::atomic_ref(done).load(std::memory_order_acquire))
        return;
    for (int i = 1; i < CcAttributeCount; i++) {
        char b[2][64];
        size_t l = strlen(attribute_names[static_cast<size_t>(i)]);

        memset(b, 0, sizeof(b));
        memcpy(b[0], attribute_names[static_cast<size_t>(i)], l);
        b[1][0] = b[1][1] = '_';
        memcpy(b[1] + 2, attribute_names[static_cast<size_t>(i)], l);
        b[1][l + 2] = b[1][l + 3] = '_';
        for (int k = 0; k < 2; k++) {
            size_t selected = 0;
            if (k) {
                selected = l + 4;
            } else {
                selected = l;
            }
            uint32_t id = port::intern_copy(b[k], selected);

            if (!attribute_directory[id >> CC_DIRECTORY_BITS])
                attribute_directory[id >> CC_DIRECTORY_BITS] =
                    static_cast<uint32_t *>(
                        common::HeapAllocator::allocate_zeroed(
                            CC_DIRECTORY_PAGE * sizeof(uint32_t)));
            attribute_directory[id >> CC_DIRECTORY_BITS]
                               [id & (CC_DIRECTORY_PAGE - 1)] =
                                   static_cast<uint32_t>(i);
        }
    }
    std::atomic_ref(done).store(true, std::memory_order_release);
}

static int attribute_lookup(uint32_t id)
{
    uint32_t *pg = attribute_directory[id >> CC_DIRECTORY_BITS];

    if (pg) {
        return static_cast<int>(pg[id & (CC_DIRECTORY_PAGE - 1)]);
    }
    return 0;
}

uint32_t token_skip_balanced(Context *c)
{
    int depth = 0;
    uint32_t last = 0;

    do { /* (...), [...] or {...} (an initializer's braces) */
        int k = tok(c)->kind;

        last = tok(c)->loc;
        if (k == lex::LexTokenLeftParen || k == lex::LexTokenLeftSquare ||
            k == lex::LexTokenLeftBrace)
            depth++;
        else if (k == lex::LexTokenRightParen ||
                 k == lex::LexTokenRightSquare || k == lex::LexTokenRightBrace)
            depth--;
        else if (token_is(c, lex::LexTokenEof))
            report_fatal(c, tok(c)->loc, "unexpected end of file in attribute");
        next(c);
    } while (depth > 0);
    return last;
}

/* a string literal argument; attr: the attribute's name (0: none).  On an error the
   argument is skipped up to its ')', so the caller's cc_token_expect() does not report again */
uint32_t attribute_string_parse(Context *c, uint32_t attr)
{
    uint32_t n = 0;

    if (!token_kind_is_string(tok(c)->kind)) {
        if (attr) {
            int l = 0;
            const char *s = identifier_name(
                attr, &l); /* as written: clang keeps '__alias__' */

            report_error(
                c, tok(c)->loc,
                "expected string literal as argument of '%.*s' attribute", l,
                s);
            for (int d = 0; !token_is(c, lex::LexTokenEof) &&
                            !token_is(c, lex::LexTokenSemicolon) &&
                            (d || !token_is(c, lex::LexTokenRightParen));
                 next(c))
                d += token_is(c, lex::LexTokenLeftParen) -
                     token_is(c, lex::LexTokenRightParen);
        } else {
            report_error(c, tok(c)->loc, "expected string literal");
        }
        return 0;
    }
    n = literal_string_parse(c);
    return node_at(c, n)->a + 1;
}

/* TODO: #2215 the complex and wide floating modes (DC, TC, TF ...) are ignored */
int attribute_mode_kind(Context *c, uint32_t id, bool sgn)
{
    int l = 0;
    const char *s = identifier_name(id, &l);
    std::array<char, 16> b = {0};

    if (l > 2 && s[0] == '_' && s[1] == '_')
        s += 2, l -= 4;
    if (l <= 0 || l >= 15)
        return 0;
    memcpy(b.data(), s, static_cast<size_t>(l));
    (void)c;
    if (!strcmp(b.data(), "SF"))
        return AstTypeFloat;
    if (!strcmp(b.data(), "DF"))
        return AstTypeDouble;
    if (!strcmp(b.data(), "QI")) {
        if (sgn) {
            return AstTypeSignedChar;
        }
        return AstTypeUnsignedChar;
    }
    if (!strcmp(b.data(), "HI")) {
        if (sgn) {
            return AstTypeShort;
        }
        return AstTypeUnsignedShort;
    }
    if (!strcmp(b.data(), "SI")) {
        if (sgn) {
            return AstTypeInt;
        }
        return AstTypeUnsignedInt;
    }
    if (!strcmp(b.data(), "DI"))
        return integer_64_kind(c, !sgn);
    if (!strcmp(b.data(), "word") || !strcmp(b.data(), "pointer"))
        return integer_pointer_kind(c, !sgn); /* the pointer's width */
    if (!strcmp(b.data(), "TI")) {
        if (sgn) {
            return AstTypeInt128;
        }
        return AstTypeUint128;
    }
    return 0;
}

/* scope of a [[...]] attribute as clang prints it: "" (none), "gnu::", "clang::" */
static const auto attribute_scopes =
    std::to_array<const char *const>({"", "gnu::", "clang::"});

/* whether clang knows attribute s for the target: GNU syntax (scope < 0, its
   __has_attribute), or [[scope::s]] (__has_c_attribute) */
static bool attribute_is_known(Context *c, int scope, std::string_view s)
{
    s = frontend::attribute_normalized(s);
    /* (WebAssembly has tail calls with -mtail-call) */
    if (s == "musttail" && pp::target_is_wasm(c->o->target) &&
        !(c->o->wasm_features & ::wasm::FeatureTailCall))
        return false;
    if (!scope)
        return frontend::attribute_answer(frontend::AttributeQuery::C, s,
                                          c->o->target) != 0;
    auto spelling = frontend::AttributeSpelling::Gnu;
    if (scope == 1)
        spelling = frontend::AttributeSpelling::CGnu;
    else if (scope == 2)
        spelling = frontend::AttributeSpelling::CClang;
    return frontend::attribute_is_known(spelling, s, c->o->target);
}

/*
 * clang's tryGetCorrectedAttrName with its SimpleTypoCorrection: the first
 * nearest spelling within (n + 2) / 3 edits, candidates whose length differs
 * by d skipped unless n / d >= 3; then only if clang knows it.  "": none
 */
static std::string_view attribute_name_correction(Context *c, int scope,
                                                  std::string_view s)
{
    s = frontend::attribute_normalized(s);
    int best = static_cast<int>(s.size() + 2) / 3 + 1;
    std::string_view found;
    for (const frontend::AttributeName &row : frontend::attribute_names) {
        if (!(row.spellings &
              static_cast<uint8_t>(frontend::AttributeSpelling::Candidate)))
            continue;
        size_t difference = std::max(row.name.size(), s.size()) -
                            std::min(row.name.size(), s.size());
        if (difference && s.size() / difference < 3)
            continue;
        int d = frontend::edit_distance(s, row.name, best - 1);
        if (d < best)
            best = d, found = row.name;
    }
    if (!best || !attribute_is_known(c, scope, found))
        return {};
    return found;
}

/* GNU __attribute__((...)) and C23 [[...]] (gnu::name is the GNU attribute) */
VNOINLINE void attribute_list_parse_slow(Context *c, Attrs *a)
{
    for (;;) {
        bool std = token_at_standard_attribute(c);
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

        if (!std && !token_is_keyword(c, KW___attribute__) &&
            !token_is_keyword(c, KW___attribute))
            break;
        bool srcbr =
            std && !(tok(c)->flags &
                     pp::PpTokenFlagFromMacro); /* [[ written in the source */

        next(c);
        if (std) {
            next(c);
        } else {
            token_expect(c, lex::LexTokenLeftParen, "'('");
            token_expect(c, lex::LexTokenLeftParen, "'('");
        }
        while (!token_is(c, close)) {
            pp::Ptok *t = tok(c);
            int an = 0,
                scope =
                    std ? 0
                        : -1; /* cc_attribute_scopes index; -1: GNU syntax */
            uint32_t loc = t->loc, sloc = t->loc, sid = 0, aid = 0;

            if (token_accept(c, lex::LexTokenComma))
                continue;
            if (std && t->kind == lex::LexTokenNumber && t->len == 1 &&
                t->s[0] == '1' && (t->flags & pp::PpTokenFlagFromMacro) &&
                token_peek(c, 1)->kind == lex::LexTokenColonColon && srcbr &&
                pp::location_spells(c->p, loc, "__clang__", 9)) {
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
                !(std && token_keyword(t)))
                token_expect(c, close, cs); /* clang: expected ']' or ')' */
            if (std && token_peek(c, 1)->kind == lex::LexTokenColonColon) {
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

                next(c);
                next(c);
                t = tok(c);
                loc = t->loc;
                if (t->kind != lex::LexTokenIdentifier && !token_keyword(t))
                    report_fatal(c, loc, "expected attribute name");
                if (!gnu) { /* other vendors: ignored, with clang's warning */
                    uint32_t end = t->loc;
                    const port::Vident *sn = &port::intern_ents[sid],
                                       *nm = &port::intern_ents[t->id];

                    next(c);
                    if (token_is(c, lex::LexTokenLeftParen))
                        end = token_skip_balanced(c);
                    {
                        diag::Span r = {.b = sloc,
                                        .e = pp::token_end_find(c->p, end)};

                        report_warning(c, "unknown-attributes", true, nullptr,
                                       sloc, &r, 1, nullptr, 0,
                                       "unknown attribute '%.*s::%.*s' ignored",
                                       static_cast<int>(sn->len), sn->s,
                                       static_cast<int>(nm->len), nm->s);
                    }
                    continue;
                }
            }
            aid = t->id; /* t is gone after next() */
            an = attribute_lookup(aid);
            /* cl's __declspec(align(N)) is __attribute__((aligned(N))) (predef.cpp's __declspec macro passes the name on) */
            if (!an && c->o->microsoft_abi && port::intern_ents[aid].len == 5 &&
                !memcmp(port::intern_ents[aid].s, "align", 5))
                an = CcAttributeAligned;
            if (!an && token_keyword(t) == KW_const)
                an = CcAttributeNone;
            const uint32_t tid =
                t->id; /* t is the queue head: stale after next() */

            if (an >= CcAttributeGccStruct &&
                !attribute_is_known(
                    c, scope,
                    {port::intern_ents[tid].s, port::intern_ents[tid].len}))
                an = cc::
                    CcAttributeNone; /* (dllimport on Linux, ms_abi on arm64: clang's unknown attribute) */
            next(c);
            switch (an) {
            case CcAttributeAligned:
                if (token_accept(c, lex::LexTokenLeftParen)) {
                    I128 v = 0;

                    constant_expression_parse(c, &v, nullptr);
                    token_expect(c, lex::LexTokenRightParen, "')'");
                    if (v <= 0 || common::popcount128(
                                      static_cast<common::UInt128>(v)) != 1)
                        report_error(c, loc,
                                     "requested alignment is not a power of 2");
                    else if (static_cast<uint32_t>(v) > a->aligned)
                        a->aligned = static_cast<uint32_t>(v);
                } else if (16 > a->aligned) {
                    a->aligned = 16;
                }
                continue;
            case CcAttributeTarget: {
                token_expect(c, lex::LexTokenLeftParen, "'('");
                uint32_t ts = attribute_string_parse(c, aid);
                token_expect(c, lex::LexTokenRightParen, "')'");
                x86_target_attribute_parse(c, a, ts, loc);
                continue;
            }
            case CcAttributeIfunc:
                if (c->o->target ==
                    pp::PpDarwin) /* (its alias would be the resolver) */
                    report_error(c, loc,
                                 "attribute 'ifunc' is not supported for "
                                 "this target");
                a->ifunc = 1;
                an = CcAttributeAlias;
                [[fallthrough]];
            case CcAttributeSection:
            case CcAttributeAlias:
            case CcAttributeVisibility:
            case CcAttributeImportModule:
            case CcAttributeImportName:
            case CcAttributeExportName:
                token_expect(c, lex::LexTokenLeftParen, "'('");
                {
                    uint32_t sloc2 = tok(c)->loc;
                    uint32_t s = attribute_string_parse(c, aid);

                    if (an == CcAttributeSection &&
                        c->o->target == pp::PpDarwin && s &&
                        !strchr(c->strs[s - 1].s, ','))
                        report_error(
                            c, sloc2,
                            "argument to 'section' attribute is not valid for "
                            "this target: "
                            "mach-o section specifier requires a segment and "
                            "section separated by a comma");
                    if (an == CcAttributeSection)
                        a->section = s;
                    else if (an == CcAttributeAlias)
                        a->alias = s;
                    else if (an == CcAttributeImportModule)
                        a->import_module = s;
                    else if (an == CcAttributeImportName)
                        a->import_name = s;
                    else if (an == CcAttributeExportName) {
                        a->export_name = s;
                        a->used = 1; /* (as clang) */
                    } else
                        a->visibility = s;
                }
                token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case CcAttributeTlsModel: {
                if (!token_accept(c, lex::LexTokenLeftParen)) {
                    report_error(c, loc,
                                 "'tls_model' attribute takes one argument");
                    continue;
                }
                uint32_t argloc = tok(c)->loc, si = 0;
                bool empty = token_is(c, lex::LexTokenRightParen);

                if (!empty)
                    si = attribute_string_parse(c, aid);
                if (empty || token_is(c, lex::LexTokenComma)) {
                    report_error(c, loc,
                                 "'tls_model' attribute takes one argument");
                    while (!token_is(c, lex::LexTokenRightParen) &&
                           !token_is(c, lex::LexTokenEof) &&
                           !token_is(c, lex::LexTokenSemicolon)) {
                        if (token_is(c, lex::LexTokenLeftParen))
                            token_skip_balanced(c);
                        else
                            next(c);
                    }
                } else if (si) {
                    auto model = static_cast<uint8_t>(
                        tls_model_parse(c->strs[si - 1].s));

                    if (!model)
                        report_error(c, argloc,
                                     "tls_model must be \"global-dynamic\", "
                                     "\"local-dynamic\", \"initial-exec\" "
                                     "or \"local-exec\"");
                    else
                        a->tlsmodel = model, a->tlsloc = loc;
                }
                token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            }
            case CcAttributeMode:
                token_expect(c, lex::LexTokenLeftParen, "'('");
                if (token_is(c, lex::LexTokenIdentifier))
                    a->mode = tok(c)->id;
                next(c);
                token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case CcAttributeCleanup:
                token_expect(c, lex::LexTokenLeftParen, "'('");
                if (token_is(c, lex::LexTokenIdentifier)) {
                    uint32_t s = symbol_lookup(c, tok(c)->id);

                    if (!s || c->syms[s].kind != AstSymbolFunction)
                        report_error(c, tok(c)->loc,
                                     "'cleanup' argument is not a function");
                    a->cleanup = s;
                    ast_builder_exceptions_ready(c, false);
                    if (s)
                        c->syms[s].flags |=
                            AstSymbolFlagReferenced | AstSymbolFlagUsed;
                }
                next(c);
                token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case CcAttributeVccCatch: {
                /* vcc_catch(exception, type, &&label, ...): a try block's catch scope (doc/PLAN-vir-eh.md E3), the
                   test hook for ast_builder_try: the scope of the variable this is on; an unwinding exception
                   whose type matches `type` (a _ZTI symbol, 0: any) continues at the label with the exception
                   pointer stored in the variable `exception` (void *) */
                std::array<uint32_t, 1 + 2 * 16> items;
                uint32_t n = 0;

                token_expect(c, lex::LexTokenLeftParen, "'('");
                items[n++] = symbol_lookup(c, tok(c)->id);
                next(c);
                while (token_accept(c, lex::LexTokenComma) &&
                       n + 2 <= 1 + 2 * 16) {
                    uint32_t ty = 0;

                    if (token_is(c, lex::LexTokenIdentifier))
                        ty = symbol_lookup(c, tok(c)->id);
                    next(c);
                    token_expect(c, lex::LexTokenComma, "','");
                    token_expect(c, lex::LexTokenAmpersandAmpersand, "'&&'");
                    items[n++] = ty;
                    items[n++] = label_reference(c, tok(c)->id, tok(c)->loc);
                    next(c);
                }
                token_expect(c, lex::LexTokenRightParen, "')'");
                a->catch_list = ast_builder_list(c, items.data(), n);
                a->catch_count = (n - 1) / 2;
                a->cleanup = items[0];
                c->syms[items[0]].flags |= cc::
                    AstSymbolFlagAddressTaken; /* (the landing pad stores it) */
                ast_builder_exceptions_ready(c, true);
                continue;
            }
            case CcAttributeCountedBy:
                token_expect(c, lex::LexTokenLeftParen, "'('");
                if (token_is(c, lex::LexTokenIdentifier))
                    a->counted_by = tok(c)->id;
                next(c);
                token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case CcAttributeMusttail:
                if (scope == 1) { /* gnu::musttail: unknown to clang */
                    report_warning(c, "unknown-attributes", true, nullptr, loc,
                                   nullptr, 0, nullptr, 0,
                                   "unknown attribute 'gnu::musttail' "
                                   "ignored");
                    break;
                }
                if (token_is(c, lex::LexTokenLeftParen)) {
                    report_error(c, loc,
                                 "'musttail' attribute takes no arguments");
                    token_skip_balanced(c);
                }
                a->musttail = loc;
                continue;
            case CcAttributePure:
            case CcAttributeConst: /* (-Wunused-value: a discarded call) */
            {
                if (an == CcAttributePure) {
                    a->pure = 1;
                } else {
                    a->pure = 2;
                }
            } break;
            case CcAttributeAddressSpace: {
                I128 space = 0;

                token_expect(c, lex::LexTokenLeftParen, "'('");
                constant_expression_parse(c, &space, nullptr);
                token_expect(c, lex::LexTokenRightParen, "')'");
                /* x86's segments (%gs, %fs, %ss) and pointer sizes: another access,
                   not one to drop; any other number is as no attribute */
                if (target_is_x86_64(c) && ((space >= 256 && space <= 258) ||
                                            (space >= 270 && space <= 272)))
                    report_error(c, loc,
                                 "address space %d is not supported yet",
                                 static_cast<int>(space));
                continue;
            }
            case CcAttributeVectorSize: {
                I128 v = 0;

                token_expect(c, lex::LexTokenLeftParen, "'('");
                constant_expression_parse(c, &v, nullptr);
                token_expect(c, lex::LexTokenRightParen, "')'");
                if (v <= 0 || !std::has_single_bit(static_cast<uint64_t>(v)) ||
                    v > 1024)
                    report_error(c, loc, "invalid vector size");
                else
                    a->vecsize = static_cast<uint32_t>(v);
                continue;
            }
            case cc::
                CcAttributeDeprecated: /* deprecated or deprecated("msg"[, "replacement"]) */
            case cc::
                CcAttributeUnavailable: /* unavailable or unavailable("msg") */
                a->depr = loc, a->deprmsg = 0,
                a->unavail = an == CcAttributeUnavailable;
                if (token_is(c, lex::LexTokenLeftParen) &&
                    token_kind_is_string(token_peek(c, 1)->kind)) {
                    next(c);
                    a->deprmsg = attribute_string_parse(c, aid);
                    if (token_accept(c, lex::LexTokenComma) &&
                        token_kind_is_string(tok(c)->kind))
                        attribute_string_parse(
                            c, aid); /* (the replacement, for a fix-it) */
                    token_expect(c, lex::LexTokenRightParen, "')'");
                }
                break;
            case CcAttributeWur:
                a->wur = 1;
                break;
            case CcAttributeNonnull: /* nonnull or nonnull(i, ...) */
                if (!token_accept(c, lex::LexTokenLeftParen)) {
                    a->nonnull |= 1;
                    continue;
                }
                if (token_accept(c, lex::LexTokenRightParen)) {
                    a->nonnull |= 1;
                    continue;
                }
                for (;;) {
                    I128 v = 0;

                    constant_expression_parse(c, &v, nullptr);
                    if (v >= 1 && v <= 31)
                        a->nonnull |= 1u << static_cast<int>(v);
                    if (!token_accept(c, lex::LexTokenComma))
                        break;
                }
                token_expect(c, lex::LexTokenRightParen, "')'");
                continue;
            case cc::
                CcAttributeFormatArg: { /* format_arg(i): the call returns its i-th argument's format */
                I128 v = 0;

                token_expect(c, lex::LexTokenLeftParen, "'('");
                constant_expression_parse(c, &v, nullptr);
                token_expect(c, lex::LexTokenRightParen, "')'");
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

                token_expect(c, lex::LexTokenLeftParen, "'('");
                if (token_is(c, lex::LexTokenIdentifier)) {
                    auto l = static_cast<size_t>(identifier_length(tok(c)->id));
                    const char *n = identifier_string(tok(c)->id);

                    if ((l == 6 && !memcmp(n, "printf", 6)) ||
                        (l == 10 && !memcmp(n, "__printf__", 10)) ||
                        (l == 10 && !memcmp(n, "gnu_printf", 10)) ||
                        (l == 14 && !memcmp(n, "__gnu_printf__", 14)))
                        arch = 1;
                    next(c);
                }
                if (token_accept(c, lex::LexTokenComma)) {
                    constant_expression_parse(c, &fi, nullptr);
                    if (token_accept(c, lex::LexTokenComma))
                        constant_expression_parse(c, &fa, nullptr);
                }
                token_expect(c, lex::LexTokenRightParen, "')'");
                if (arch && fi >= 1 && fi <= 255 && fa >= 0 && fa <= 255) {
                    a->fmt = arch << 16 | static_cast<uint32_t>(fi) << 8 |
                             static_cast<uint32_t>(fa);
                } else {
                    a->fmt = 0;
                }
                continue;
            }
            case CcAttributeNodiscard:
                a->wur = 2;
                break;
            case cc::
                CcAttributeExtVector: { /* ext_vector_type(AST_NODE): AST_NODE elements (typedefs only) */
                I128 v = 0;

                token_expect(c, lex::LexTokenLeftParen, "'('");
                constant_expression_parse(c, &v, nullptr);
                token_expect(c, lex::LexTokenRightParen, "')'");
                if (v <= 0 || v > 4096)
                    report_error(c, loc, "invalid vector size");
                else
                    a->extvec = static_cast<uint32_t>(v);
                continue;
            }
            case CcAttributeMsStruct:
            case CcAttributeGccStruct:
                if (an == CcAttributeMsStruct ? a->gcc_struct : a->ms_struct) {
                    report_error(
                        c, loc, "'%s' and '%s' attributes are not compatible",
                        an == CcAttributeMsStruct ? "ms_struct" : "gcc_struct",
                        an == CcAttributeMsStruct ? "gcc_struct" : "ms_struct");
                    report_note(c,
                                an == CcAttributeMsStruct ? a->gcc_struct
                                                          : a->ms_struct,
                                "conflicting attribute is here");
                } else if (an == CcAttributeMsStruct) {
                    a->ms_struct = loc;
                } else {
                    a->gcc_struct = loc;
                }
                break;
            case CcAttributeMsAbi:
            case CcAttributeSysvAbi:
                a->fnabi = an == CcAttributeMsAbi ? CcFnabiMs : CcFnabiSysv,
                a->fnabi_loc = loc;
                break;
            case CcAttributeDllimport:
                if (a->dll != CcDllexport)
                    a->dll = CcDllimport;
                break; /* (dllexport wins, as clang) */
            case CcAttributeDllexport:
                a->dll = CcDllexport;
                break;
            case CcAttributeStdcall:
            case CcAttributeFastcall:
            case CcAttributeThiscall:
            case CcAttributePascal:
                /* x86-64: 32-bit conventions; Windows ignores all but pascal silently (clang) */
                if (an == CcAttributePascal || !target_is_windows(c)) {
                    const port::Vident *nm = &port::intern_ents[tid];
                    diag::Span r = {.b = loc,
                                    .e = pp::token_end_find(c->p, loc)};

                    report_warning(c, "ignored-attributes", true, nullptr, loc,
                                   &r, 1, nullptr, 0,
                                   "'%.*s' calling convention is not "
                                   "supported for this target",
                                   static_cast<int>(nm->len), nm->s);
                }
                break;
            case CcAttributeCdecl:
            case CcAttributeVectorcall:
            case CcAttributeRegcall:
                break; /* x86-64: the target's own convention */
            case CcAttributePacked:
                a->packed = 1;
                break;
            case CcAttributeWeak:
                a->weak = 1;
                break;
            case CcAttributeUsed:
                a->used = 1;
                a->flags |= CcAttributeFlagUsed;
                break;
            case CcAttributeUnused:
                a->unused = 1;
                break;
            case CcAttributeNoreturn:
                a->noreturn = 1;
                break;
            case CcAttributeAlwaysInline:
                a->always_inline = 1;
                break;
            case CcAttributeInterrupt:
                a->interrupt = 1;
                a->noinline = 1;
                break;
            case CcAttributeNoinline:
                a->noinline = 1;
                break;
            case CcAttributePreserveMost:
            case CcAttributePreserveAll:
                if (target_is_windows(c)) {
                    report_error(c, loc,
                                 "'%s' is not supported for this target",
                                 attribute_names[static_cast<size_t>(an)]);
                } else if (an == CcAttributePreserveAll) {
                    a->preserve = AstPreserveAll;
                } else if (a->preserve != AstPreserveAll) {
                    a->preserve = AstPreserveMost;
                }
                break;
            case CcAttributePreserveNone:
                /* its arguments travel in other registers: a call or a
                   definition compiled as the C convention's is wrong */
                report_error(c, loc, "'preserve_none' is not supported");
                break;
            case CcAttributeNoinstr:
                a->noinstr = 1;
                break;
            case CcAttributeNodebug:
                a->flags |= CcAttributeFlagNodebug;
                break;
            case CcAttributeNoStackProtector:
                a->flags |= CcAttributeFlagNoStackProtector;
                break;
            case CcAttributeReturnsTwice:
                a->flags |= CcAttributeFlagTailReturnsTwice;
                break;
            case CcAttributeDisableTailCalls:
                a->flags |= CcAttributeFlagTailDisable;
                break;
            case CcAttributeNotTailCalled:
                a->flags |= CcAttributeFlagTailNotCalled;
                break;
            case CcAttributeOptnone:
                a->flags |= CcAttributeFlagOptnone;
                break;
            case CcAttributeNaked: /* (clang inlines none either) */
                a->flags |= CcAttributeFlagNaked;
                a->noinline = 1;
                break;
            case CcAttributeOverloadable:
                a->overloadable = 1;
                break;
            case cc::
                CcAttributePassObjectSize: /* as enable_if for ranking: glibc's fortify wrappers have precedence */
            case cc::
                CcAttributeEnableIf: /* its arguments are skipped below; only the count ranks overloads */
                if (a->enable_if < 255)
                    a->enable_if++;
                break;
            case CcAttributeGnuInline:
                a->gnu_inline = 1;
                break;
            case CcAttributeTransparentUnion:
                a->transparent = 1;
                break;
            case CcAttributeConstructor:
            case CcAttributeDestructor:
                if (an == CcAttributeConstructor)
                    a->constructor = 1;
                else
                    a->destructor = 1;
                if (token_is(c, lex::LexTokenLeftParen)) {
                    /* the priority: lower runs first */
                    I128 v = 0;

                    next(c);
                    constant_expression_parse(c, &v, nullptr);
                    token_expect(c, lex::LexTokenRightParen, "')'");
                    if (v < 0 || v > 65535)
                        report_error(c, loc, "'%s' priority out of range",
                                     an == CcAttributeConstructor
                                         ? "constructor"
                                         : "destructor");
                    else
                        a->prio = static_cast<uint16_t>(v);
                }
                continue;
            case CcAttributeCold:
                a->cold = 1;
                break;
            case CcAttributeNonstring:
                a->nonstring = 1;
                break;
            case CcAttributeMayAlias:
                a->may_alias = 1;
                c->may_alias_count++;
                break;
            case cc::
                CcAttributeError: /* a call left after folding is a build error */
                a->error_fn = 1;
                if (token_is(c, lex::LexTokenLeftParen) &&
                    token_kind_is_string(token_peek(c, 1)->kind)) {
                    next(c);
                    a->errmsg = attribute_string_parse(c, aid);
                    token_expect(c, lex::LexTokenRightParen, "')'");
                }
                break;
            default:
                break;
            }
            {
                uint32_t end = loc;
                const port::Vident *nm = &port::intern_ents[tid];

                if (token_is(c, lex::LexTokenLeftParen))
                    end = token_skip_balanced(c);
                if (an == CcAttributeNone &&
                    !attribute_is_known(c, scope, {nm->s, nm->len})) {
                    /* [[gnu::x]]: from the scope, printed as gnu:: (also for __gnu__::) */
                    const char *sp = nullptr;
                    if (scope > 0) {
                        sp = attribute_scopes[static_cast<size_t>(scope)];
                    } else {
                        sp = "";
                    }
                    diag::Span r = {.b = sloc,
                                    .e = pp::token_end_find(c->p, end)};
                    std::string_view written{nm->s, nm->len};
                    std::string_view fix =
                        attribute_name_correction(c, scope, written);

                    if (scope >=
                        0) /* [[__x__]] prints as x, __attribute__((__x__)) as written */
                        written = frontend::attribute_normalized(written);

                    if (!fix.empty()) {
                        std::array<char, 160> fb;
                        diag::Fixit fx = {.b = sloc,
                                          .e = pp::token_end_find(c->p, loc),
                                          .s = fb.data(),
                                          .app = 0};

                        snprintf(fb.data(), sizeof(fb), "%s%.*s", sp,
                                 static_cast<int>(fix.size()), fix.data());
                        report_warning(c, "unknown-attributes", true, nullptr,
                                       sloc, &r, 1, &fx, 1,
                                       "unknown attribute '%s%.*s' ignored; "
                                       "did you mean '%s'?",
                                       sp, static_cast<int>(written.size()),
                                       written.data(), fb.data());
                    } else {
                        report_warning(c, "unknown-attributes", true, nullptr,
                                       sloc, &r, 1, nullptr, 0,
                                       "unknown attribute '%s%.*s' ignored", sp,
                                       static_cast<int>(written.size()),
                                       written.data());
                    }
                }
            }
        }
        token_expect(c, close, cs);
        token_expect(c, close, cs);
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
    if (attribute_is_empty(from))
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
        char *t = static_cast<char *>(static_cast<void *>(&to->packed));
        const char *f =
            static_cast<const char *>(static_cast<const void *>(&from->packed));
        uint64_t a = 0, b = 0;

        memcpy(&a, t, 8), memcpy(&b, f, 8), a |= b, memcpy(t, &a, 8);
        memcpy(&a, t + 8, 8), memcpy(&b, f + 8, 8), a |= b,
            memcpy(t + 8, &a, 8);
        t[16] |= f[16], t[17] |= f[17];
    }
}

/* GNU asm("label") after a declarator: the location of the label's string,
   0 none */
uint32_t asm_label_parse(Context *c, Attrs *a)
{
    int kw = token_keyword(tok(c));

    if (kw != KW_asm && kw != KW___asm__ && kw != KW___asm)
        return 0;
    if (kw == KW_asm)
        report_extension(at_token(c, "asm"), "language-extension-token",
                         warning_group_pedantic, tok(c)->loc, "extension used");
    next(c);
    token_expect(c, lex::LexTokenLeftParen, "'('");
    uint32_t loc = tok(c)->loc;

    /* clang: the label is an ordinary string literal, and not an empty one */
    bool wide = token_kind_is_string(tok(c)->kind) &&
                tok(c)->kind != lex::LexTokenString;
    a->asmname = attribute_string_parse(c, 0);
    if (wide)
        report_error(c, loc, "cannot use wide string literal in 'asm'");
    else if (a->asmname && !*c->strs[a->asmname - 1].s)
        report_error(c, loc, "cannot use an empty string literal in 'asm'");
    token_expect(c, lex::LexTokenRightParen, "')'");
    return loc;
}

} // namespace cc

} // extern "C++"
