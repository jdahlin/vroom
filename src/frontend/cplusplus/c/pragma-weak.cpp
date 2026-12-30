/* vcc front end: #pragma weak and #pragma redefine_extname, pending names and aliases */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- #pragma weak ---------------- */

/*
 * clang's rules: "#pragma weak n" makes the external function or variable n
 * weak, now or at its first declaration; "#pragma weak a = t" declares a, a
 * weak alias of t, now or when t is first declared.  Pending ones left at the
 * end are reported.  Like clang's code generator, a function or variable
 * already defined or named before the pragma keeps its binding.
 * "#pragma redefine_extname n a" gives the external n the symbol name a in the
 * same way; one left at the end is not reported.
 */
static void pragma_weak_push(cc::Context *c, uint32_t key, uint32_t alias,
                             uint32_t loc, uint32_t s)
{
    c->pweak.push_back({.key = key, .alias = alias, .loc = loc, .sym = s});
}

static uint32_t pragma_weak_identifier_string(cc::Context *c, uint32_t id)
{
    int l = 0;
    const char *s = cc::identifier_name(id, &l);
    /* vintern_hash reads 16 bytes past the name (cc_symbol_global_find) */
    char *k =
        static_cast<char *>(cc::heap_allocate(c, static_cast<size_t>(l) + 16));

    memcpy(k, s, static_cast<size_t>(l));
    memset(k + l, 0, 16);
    c->strs[c->nstr++] =
        VCC_LITERAL(Cstr, k, (uint32_t)l + 1, 1, lex::LexTokenString);
    return c->nstr; /* (attrs hold index + 1) */
}

/* alias: a weak alias of t (clang: a clone of t's declaration) */
static void pragma_weak_alias(cc::Context *c, uint32_t t, uint32_t alias,
                              uint32_t loc)
{
    Attrs at = {};
    uint32_t a = cc::symbol_file_scope_find(c, alias);

    at.weak = 1;
    at.alias = cc::pragma_weak_identifier_string(c, c->syms[t].name);
    if (!a) {
        a = cc::symbol_new(c, c->syms[t].kind, alias, c->syms[t].ty, loc);
        c->syms[a].flags |= cc::AstSymbolFlagGlobal;
        c->syms[a].depth = 0;
        if (c->depth == 0)
            cc::symbol_bind(c, a);
        c->toplevel[c->ntoplevel++] = a;
    }
    cc::attribute_apply_symbol(c, &c->syms[a], &at);
    cc::pragma_weak_push(c, t, alias, loc, a);
}

static bool pragma_weak_is_identifier_character(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '$';
}

static const char *pragma_weak_space_skip(const char *s, const char *e)
{
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    return s;
}

/* the identifier at *s, interned, or 0 */
static uint32_t pragma_weak_identifier_parse(const char **s, const char *e)
{
    const char *b = *s, *q = b;
    std::array<char, 256 + 16> buf = {0};

    if (q < e && !(*q >= '0' && *q <= '9'))
        while (q < e && cc::pragma_weak_is_identifier_character(*q))
            q++;
    if (q == b || q - b > 256)
        return 0;
    memcpy(buf.data(), b, static_cast<size_t>(q - b));
    *s = q;
    return port::vintern(
        buf.data(), static_cast<size_t>(q - b),
        port::intern_hash(buf.data(), static_cast<size_t>(q - b)));
}

static bool pragma_weak_is_function_or_variable(const cc::Sym *y)
{
    return y->kind == cc::AstSymbolFunction || y->kind == cc::AstSymbolVariable;
}

/* the symbol of y is made after the pragma: clang's code generator has not
   named one that is neither defined nor used */
static bool pragma_weak_symbol_is_open(const cc::Sym *y)
{
    return y->sc != cc::AstStorageStatic &&
           !(y->flags &
             (cc::AstSymbolFlagDefined | cc::AstSymbolFlagReferenced));
}

/* #pragma redefine_extname: y's symbol is named `name`, unless y has a label */
static void pragma_extname_apply(cc::Context *c, cc::Sym *y, uint32_t name)
{
    if (y->attrs && c->attr[y->attrs].asmname)
        return;
    if (y->sc == cc::AstStorageStatic) {
        const char *kind = "variable";
        if (y->kind == cc::AstSymbolFunction)
            kind = "function";
        cc::report_warning(
            c, "pragmas", true, nullptr, y->loc, nullptr, 0, nullptr, 0,
            "#pragma redefine_extname is applicable to external C declarations "
            "only; not applied to %s '%.*s'",
            kind, cc::identifier_length(y->name),
            cc::identifier_string(y->name));
        return;
    }
    Attrs at = {};
    at.asmname = cc::pragma_weak_identifier_string(c, name);
    cc::attribute_apply_symbol(c, y, &at);
}

/* s .. e: the text after "weak" or "redefine_extname"; base: the directive's
   text, at loc + 1 */
void pragma_weak_parse(cc::Context *c, const char *s, const char *e,
                       const char *base, uint32_t loc, bool renames)
{
    uint32_t name = 0, target = 0, nl = 0, k = 0;
    const char *kind = "weak";
    if (renames)
        kind = "redefine_extname";

#define CC_PRAGMA_WEAK_LOCATION(p) (loc + 1 + (uint32_t)((p) - base))
    s = cc::pragma_weak_space_skip(s, e);
    nl = CC_PRAGMA_WEAK_LOCATION(s);
    name = cc::pragma_weak_identifier_parse(&s, e);
    s = cc::pragma_weak_space_skip(s, e);
    bool second = name && renames;
    if (name && !renames && s < e && *s == '=') {
        s = cc::pragma_weak_space_skip(s + 1, e);
        second = true;
    }
    if (second) {
        target = cc::pragma_weak_identifier_parse(&s, e);
        s = cc::pragma_weak_space_skip(s, e);
    }
    if (!name || (second && !target)) {
        cc::report_warning(c, "ignored-pragmas", true, nullptr,
                           CC_PRAGMA_WEAK_LOCATION(s), nullptr, 0, nullptr, 0,
                           "expected identifier in '#pragma %s' - ignored",
                           kind);
        return;
    }
    if (s < e) {
        cc::report_warning(c, "ignored-pragmas", true, nullptr,
                           CC_PRAGMA_WEAK_LOCATION(s), nullptr, 0, nullptr, 0,
                           "extra tokens at end of '#pragma %s' - ignored",
                           kind);
        return;
    }
#undef CC_PRAGMA_WEAK_LOCATION
    cc::declaration_cache_kill(
        c); /* (the pending list is not in the declaration cache's snapshots) */
    if (renames) {
        k = cc::symbol_file_scope_find(c, name);
        if (!k || !cc::pragma_weak_is_function_or_variable(&c->syms[k]))
            c->pweak.push_back(
                {.key = name, .alias = target, .loc = nl, .renames = true});
        else if (c->syms[k].sc == cc::AstStorageStatic ||
                 cc::pragma_weak_symbol_is_open(&c->syms[k]))
            cc::pragma_extname_apply(c, &c->syms[k], target);
        return;
    }
    uint32_t name_2 = 0;
    if (target) {
        name_2 = target;
    } else {
        name_2 = name;
    }
    k = cc::symbol_file_scope_find(c, name_2);
    if (k && cc::pragma_weak_is_function_or_variable(&c->syms[k])) {
        cc::Sym *y = &c->syms[k];

        if (target)
            cc::pragma_weak_alias(c, k, name, nl);
        else if (cc::pragma_weak_symbol_is_open(y))
            y->flags |= cc::AstSymbolFlagWeak;
        else if (!(y->flags & cc::AstSymbolFlagDefined))
            c->pweak.push_back({.key = k, .loc = nl, .when_defined = true});
        return;
    }
    uint32_t alias = 0;
    if (target) {
        alias = name;
    } else {
        alias = 0;
    }
    uint32_t selected = 0;
    if (target) {
        selected = target;
    } else {
        selected = name;
    }
    cc::pragma_weak_push(c, selected, alias, nl, 0);
}

/* s was just declared: the pragmas waiting for it */
void pragma_weak_declared(cc::Context *c, uint32_t s)
{
    cc::Sym *y = &c->syms[s];

    if (!cc::pragma_weak_is_function_or_variable(y) ||
        !(y->flags & cc::AstSymbolFlagGlobal))
        return;
    /* (the first of several, as clang) */
    for (const cc::Pweak &w : c->pweak)
        if (w.renames && w.key == y->name) {
            cc::pragma_extname_apply(c, y, w.alias);
            break;
        }
    if (y->sc == cc::AstStorageStatic)
        return;
    for (uint32_t i = 0; i < c->pweak.size();) {
        cc::Pweak w = c->pweak[i];

        if (w.sym || w.renames || w.when_defined || w.key != y->name) {
            i++;
            continue;
        }
        c->pweak.erase(c->pweak.begin() + i);
        if (w.alias)
            cc::pragma_weak_alias(c, s, w.alias, w.loc);
        else
            c->syms[s].flags |= cc::AstSymbolFlagWeak;
    }
}

/* the end of the TU: never declared, or an alias of nothing */
void pragma_weak_finish(cc::Context *c)
{
    int st = diag::warning_state(pp::diagnostics(c->p), "", true, nullptr);

    for (uint32_t i = 0; i < c->pweak.size(); i++) {
        const struct cc::Pweak *w = &c->pweak[i];

        if (w->when_defined) {
            if (c->syms[w->key].flags &
                (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative))
                c->syms[w->key].flags |= cc::AstSymbolFlagWeak;
            continue;
        }
        if (!w->sym && !w->renames && st &&
            !pp::location_is_in_system_header(c->p, w->loc))
            cc::report(c, st == 2 ? "error" : "warning", w->loc, nullptr, 0,
                       nullptr, 0, "weak identifier '%.*s' never declared%s",
                       cc::identifier_length(w->key),
                       cc::identifier_string(w->key),
                       st == 2 ? " [-Werror]" : "");
    }
    for (uint32_t i = 0; c->o->emit && i < c->pweak.size();
         i++) { /* (clang: its code generator) */
        const struct cc::Pweak *w = &c->pweak[i];
        const cc::Sym *t = &c->syms[w->key];

        if (w->sym && !(t->kind == cc::AstSymbolFunction
                            ? (t->flags & cc::AstSymbolFlagDefined) && t->body
                            : (t->flags & (cc::AstSymbolFlagDefined |
                                           cc::AstSymbolFlagTentative)))) {
            cc::report_error(
                c, w->loc,
                "alias must point to a defined variable or function");
            cc::report_note(c, w->loc,
                            "the function or variable specified in an alias "
                            "must refer to its mangled name");
        }
    }
}

} // namespace cc

} // extern "C++"
