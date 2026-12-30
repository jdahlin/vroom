/* vcc front end: warnings for variables, statics and typedefs that were never used */
module;

#include <stdint.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* errors other than clang's DefaultError warnings (-Wint-conversion...): clang's
   hasUncompilableErrorOccurred */
static uint32_t report_hard_error_count(Context *c)
{
    uint32_t ce = static_cast<uint32_t>(c->errors),
             pe = static_cast<uint32_t>(pp::error_count(c->p)),
             e = ce > pe ? ce : pe;

    if (e > c->nconv) {
        return e - c->nconv;
    }
    return 0;
}

/* -Wunused-variable: a block-scope variable never named (clang's
   ActOnPopScope, in declaration order) */
void unused_variables_report(Context *c, uint32_t m)
{
    static constexpr const char *const g[] = {"unused", "all", "most", nullptr};

    for (uint32_t i = m; i < c->nsstack; i++) {
        Sym *y = &c->syms[c->sstack[i]];
        const Attrs *a = nullptr;
        if (y->attrs) {
            a = &c->attr[y->attrs];
        } else {
            a = nullptr;
        }
        diag::Span r{};

        if (y->kind != AstSymbolVariable || !y->name ||
            (y->flags &
             (AstSymbolFlagParameter | AstSymbolFlagAttributeUsed)) ||
            y->sc == AstStorageExtern ||
            (a && (a->unused || a->cleanup || a->used)))
            continue;
        if (y->flags &
            AstSymbolFlagReferenced) { /* -Wunused-but-set-variable: only assigned */
            if (!y->nref) {
                diag::Info d = {
                    .what = "warning",
                    .loc = y->loc,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = identifier_string(y->name),
                    .mlen = static_cast<uint32_t>(identifier_length(y->name))};
                static constexpr const char *const gb[] = {
                    "unused-but-set", "unused", "all", "most", nullptr};

                diag::warning_report(
                    pp::diagnostics(c->p), "unused-but-set-variable", false, gb,
                    &d, "variable '%.*s' set but not used",
                    identifier_length(y->name), identifier_string(y->name));
            }
            continue;
        }
        r = VCC_LITERAL(diag::Span, y->loc, pp::token_end_find(c->p, y->loc));
        {
            diag::Info d = {
                .what = "warning",
                .loc = y->loc,
                .r = &r,
                .nr = 1,
                .fx = nullptr,
                .nfx = 0,
                .ms = identifier_string(y->name),
                .mlen = static_cast<uint32_t>(identifier_length(y->name))};

            diag::warning_report(pp::diagnostics(c->p), "unused-variable",
                                 false, g, &d, "unused variable '%.*s'",
                                 identifier_length(y->name),
                                 identifier_string(y->name));
        }
    }
}

/* -Wunused-variable, -Wunused-const-variable: a static file-scope variable
   of the main file never named, at its definition (clang's end of TU) */
void unused_statics_report(Context *c)
{
    static constexpr const char *const g[] = {"unused", "all", "most", nullptr};
    static constexpr const char *const gc[] = {"unused-variable", "unused",
                                               "all", "most", nullptr};

    if (report_hard_error_count(c))
        return;
    for (uint32_t i = 1; i < c->nsym; i++) /* alias("f") uses f */
        if (c->syms[i].attrs && c->attr[c->syms[i].attrs].alias) {
            uint32_t t = symbol_global_find(
                c, c->strs[c->attr[c->syms[i].attrs].alias - 1].s);

            if (t)
                c->syms[t].flags |= AstSymbolFlagUsed;
        }
    for (uint32_t i = 1; i < c->nsym; i++) {
        const Sym *y = &c->syms[i];
        uint32_t at = 0;
        bool ref = false, used = false, skip = false,
             fn = y->kind == AstSymbolFunction;

        if ((y->kind != AstSymbolVariable && !fn) || y->depth ||
            y->sc != AstStorageStatic || !y->name ||
            symbol_lookup(c, y->name) != i ||
            (y->flags & AstSymbolFlagOverload))
            continue;
        for (uint32_t s = i; s; s = c->syms[s].next) {
            const Sym *z = &c->syms[s];
            const Attrs *a = nullptr;
            if (z->attrs) {
                a = &c->attr[z->attrs];
            } else {
                a = nullptr;
            }

            ref |= (z->flags & AstSymbolFlagReferenced) != 0;
            used |=
                (z->flags & (AstSymbolFlagAttributeUsed | AstSymbolFlagUsed |
                             AstSymbolFlagAddressTaken)) != 0;
            skip |= a && (a->unused || a->used || a->alias || a->constructor ||
                          a->destructor);
        }
        if (y->defloc) {
            at = y->defloc;
        } else {
            at = y->loc;
        }
        if (used || skip ||
            !pp::location_is_in_main_file(
                c->p,
                at) /* clang: also a non-inline header function (vcc: its references from unparsed lazy bodies are unknown) */)
            continue;
        {
            AstQualifiedType t = y->ty;
            bool k = false;
            diag::Span r = {.b = at, .e = pp::token_end_find(c->p, at)};
            diag::Info d = {
                .what = "warning",
                .loc = at,
                .r = &r,
                .nr = 1,
                .fx = nullptr,
                .nfx = 0,
                .ms = identifier_string(y->name),
                .mlen = static_cast<uint32_t>(identifier_length(y->name))};

            if (!fn) {
                while (type_kind(c, t) == AstTypeArray)
                    t = ast_qualified_type(
                        ast_type_index(type_at(c, t)->base),
                        ast_type_qualifiers(type_at(c, t)->base) |
                            ast_type_qualifiers(t));
                k = (ast_type_qualifiers(t) & AstQualifierConst) != 0;
            }
            if (ref) { /* named only where it is not evaluated (sizeof, typeof) */
                static constexpr const char *const gu[] = {
                    "unused-function", "unused", "all", "most", nullptr};

                diag::warning_report(
                    pp::diagnostics(c->p), "unneeded-internal-declaration",
                    false, gu, &d,
                    "%s '%.*s' is not needed and will not be emitted",
                    fn ? "function" : "variable", identifier_length(y->name),
                    identifier_string(y->name));
            } else if (fn)
                diag::warning_report(pp::diagnostics(c->p), "unused-function",
                                     false, g, &d, "unused function '%.*s'",
                                     identifier_length(y->name),
                                     identifier_string(y->name));
            else
                diag::warning_report(
                    pp::diagnostics(c->p),
                    k ? "unused-const-variable" : "unused-variable", false,
                    k ? gc : g, &d, "unused variable '%.*s'",
                    identifier_length(y->name), identifier_string(y->name));
        }
    }
}

/* -Wunused-local-typedef: a block-scope typedef never named (clang: at the end of the TU) */
void unused_typedefs_report(Context *c)
{
    static constexpr const char *const g[] = {"unused-local-typedefs", "unused",
                                              "all", "most", nullptr};

    if (c->errors || pp::error_count(c->p))
        return;
    for (uint32_t i = 1; i < c->nsym; i++) {
        const Sym *y = &c->syms[i];
        const Attrs *a = nullptr;
        if (y->attrs) {
            a = &c->attr[y->attrs];
        } else {
            a = nullptr;
        }

        if (y->kind != AstSymbolTypedef || !y->depth || !y->name ||
            (y->flags & AstSymbolFlagReferenced) ||
            (a && (a->unused || a->used)))
            continue;
        {
            diag::Info d = {
                .what = "warning",
                .loc = y->loc,
                .r = nullptr,
                .nr = 0,
                .fx = nullptr,
                .nfx = 0,
                .ms = identifier_string(y->name),
                .mlen = static_cast<uint32_t>(identifier_length(y->name))};

            diag::warning_report(pp::diagnostics(c->p), "unused-local-typedef",
                                 false, g, &d, "unused typedef '%.*s'",
                                 identifier_length(y->name),
                                 identifier_string(y->name));
        }
    }
}

} // namespace cc

} // extern "C++"
