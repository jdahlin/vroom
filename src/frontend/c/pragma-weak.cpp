/* vcc front end: #pragma weak, pending names and aliases */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"

namespace cc
{

/* ---------------- #pragma weak ---------------- */

/*
 * clang's rules: "#pragma weak n" makes the external function or variable n
 * weak, now or at its first declaration; "#pragma weak a = t" declares a, a
 * weak alias of t, now or when t is first declared.  Pending ones left at the
 * end are reported.  Like clang's code generator, a function or variable
 * already defined or named before the pragma keeps its binding.
 */
static void pragma_weak_push(cc::Context *c, uint32_t key, uint32_t alias,
                             uint32_t loc, uint32_t s)
{
    if (c->npweak == c->cpweak) {
        if (c->cpweak) {
            c->cpweak = 2 * c->cpweak;
        } else {
            c->cpweak = 8;
        }
        c->pweak = static_cast<cc::pweak *>(
            realloc(c->pweak, c->cpweak * sizeof(*c->pweak)));
    }
    c->pweak[c->npweak++] = VCC_LITERAL(struct cc::pweak, key, alias, loc, s);
}

static uint32_t pragma_weak_identifier_string(cc::Context *c, uint32_t id)
{
    int l;
    const char *s = cc::identifier_name(id, &l);
    /* vintern_hash reads 16 bytes past the name (cc_symbol_global_find) */
    char *k =
        static_cast<char *>(cc::heap_allocate(c, static_cast<size_t>(l) + 16));

    memcpy(k, s, static_cast<size_t>(l));
    memset(k + l, 0, 16);
    c->strs[c->nstr++] =
        VCC_LITERAL(cstr, k, (uint32_t)l + 1, 1, lex::LEX_TOKEN_STRING);
    return c->nstr; /* (attrs hold index + 1) */
}

/* alias: a weak alias of t (clang: a clone of t's declaration) */
static void pragma_weak_alias(cc::Context *c, uint32_t t, uint32_t alias,
                              uint32_t loc)
{
    attrs at = {.x86_features.bits[0] = 0};
    uint32_t a = cc::symbol_file_scope_find(c, alias);

    at.weak = 1;
    at.alias = cc::pragma_weak_identifier_string(c, c->syms[t].name);
    if (!a) {
        a = cc::symbol_new(c, c->syms[t].kind, alias, c->syms[t].ty, loc);
        c->syms[a].flags |= cc::AST_SYMBOL_FLAG_GLOBAL;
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
    return common::vintern(
        buf.data(), static_cast<size_t>(q - b),
        common::intern_hash(buf.data(), static_cast<size_t>(q - b)));
}

static bool pragma_weak_is_function_or_variable(const cc::sym *y)
{
    return y->kind == cc::AST_SYMBOL_FUNCTION ||
           y->kind == cc::AST_SYMBOL_VARIABLE;
}

/* s .. e: the text after "weak"; base: the directive's text, at loc + 1 */
CC_PRIVATE void pragma_weak_parse(cc::Context *c, const char *s, const char *e,
                                  const char *base, uint32_t loc)
{
    uint32_t name, target = 0, nl, k;

#define CC_PRAGMA_WEAK_LOCATION(p) (loc + 1 + (uint32_t)((p) - base))
    s = cc::pragma_weak_space_skip(s, e);
    nl = CC_PRAGMA_WEAK_LOCATION(s);
    if (!(name = cc::pragma_weak_identifier_parse(&s, e))) {
        cc::report_warning(c, "ignored-pragmas", true, nullptr,
                           CC_PRAGMA_WEAK_LOCATION(s), nullptr, 0, nullptr, 0,
                           "expected identifier in '#pragma weak' - ignored");
        return;
    }
    s = cc::pragma_weak_space_skip(s, e);
    if (s < e && *s == '=') {
        s = cc::pragma_weak_space_skip(s + 1, e);
        if (!(target = cc::pragma_weak_identifier_parse(&s, e))) {
            cc::report_warning(
                c, "ignored-pragmas", true, nullptr, CC_PRAGMA_WEAK_LOCATION(s),
                nullptr, 0, nullptr, 0,
                "expected identifier in '#pragma weak' - ignored");
            return;
        }
        s = cc::pragma_weak_space_skip(s, e);
    }
    if (s < e) {
        cc::report_warning(c, "ignored-pragmas", true, nullptr,
                           CC_PRAGMA_WEAK_LOCATION(s), nullptr, 0, nullptr, 0,
                           "extra tokens at end of '#pragma weak' - ignored");
        return;
    }
#undef CC_PRAGMA_WEAK_LOCATION
    driver::declaration_cache_kill(
        c); /* (the pending list is not in the declaration cache's snapshots) */
    uint32_t name_2;
    if (target) {
        name_2 = target;
    } else {
        name_2 = name;
    }
    k = cc::symbol_file_scope_find(c, name_2);
    if (k && cc::pragma_weak_is_function_or_variable(&c->syms[k])) {
        cc::sym *y = &c->syms[k];

        if (target)
            cc::pragma_weak_alias(c, k, name, nl);
        else if (y->sc != cc::AST_STORAGE_STATIC &&
                 !(y->flags & (cc::AST_SYMBOL_FLAG_DEFINED |
                               cc::AST_SYMBOL_FLAG_REFERENCED)))
            y->flags |= cc::AST_SYMBOL_FLAG_WEAK;
        return;
    }
    uint32_t alias;
    if (target) {
        alias = name;
    } else {
        alias = 0;
    }
    uint32_t selected;
    if (target) {
        selected = target;
    } else {
        selected = name;
    }
    cc::pragma_weak_push(c, selected, alias, nl, 0);
}

/* s was just declared: the pragmas waiting for it */
CC_PRIVATE void pragma_weak_declared(cc::Context *c, uint32_t s)
{
    const cc::sym *y = &c->syms[s];

    if (!cc::pragma_weak_is_function_or_variable(y) ||
        !(y->flags & cc::AST_SYMBOL_FLAG_GLOBAL) ||
        y->sc == cc::AST_STORAGE_STATIC)
        return;
    for (uint32_t i = 0; i < c->npweak;) {
        cc::pweak w = c->pweak[i];

        if (w.sym || w.key != y->name) {
            i++;
            continue;
        }
        memmove(&c->pweak[i], &c->pweak[i + 1],
                (c->npweak - i - 1) * sizeof(*c->pweak));
        c->npweak--;
        if (w.alias)
            cc::pragma_weak_alias(c, s, w.alias, w.loc);
        else
            c->syms[s].flags |= cc::AST_SYMBOL_FLAG_WEAK;
    }
}

/* the end of the TU: never declared, or an alias of nothing */
CC_PRIVATE void pragma_weak_finish(cc::Context *c)
{
    int st = pp::diag_warning_state(c->p, "", true, nullptr);

    for (uint32_t i = 0; i < c->npweak; i++) {
        const struct cc::pweak *w = &c->pweak[i];

        if (!w->sym && st && !pp::location_is_in_system_header(c->p, w->loc))
            cc::report(c, st == 2 ? "error" : "warning", w->loc, nullptr, 0,
                       nullptr, 0, "weak identifier '%.*s' never declared%s",
                       CC_IDENTIFIER(w->key), st == 2 ? " [-Werror]" : "");
    }
    for (uint32_t i = 0; c->o->emit && i < c->npweak;
         i++) { /* (clang: its code generator) */
        const struct cc::pweak *w = &c->pweak[i];
        const cc::sym *t = &c->syms[w->key];

        if (w->sym &&
            !(t->kind == cc::AST_SYMBOL_FUNCTION
                  ? (t->flags & cc::AST_SYMBOL_FLAG_DEFINED) && t->body
                  : (t->flags & (cc::AST_SYMBOL_FLAG_DEFINED |
                                 cc::AST_SYMBOL_FLAG_TENTATIVE)))) {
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
