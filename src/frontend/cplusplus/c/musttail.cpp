/*
 * clang's musttail (__attribute__((musttail)), [[clang::musttail]]) on a return statement: the call
 * returned must be a tail call.  The rules are clang's (SemaStmt's checkMustTailAttr); code
 * generation guarantees the jump or gives an error (codegen/musttail.cpp).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* after the attribute list a, in a statement: musttail applies to the return statement that follows */
void musttail_attribute_note(cc::Context *c, const Attrs *a)
{
    if (!a->musttail)
        return;
    if (cc::token_is_keyword(c, cc::KW_return) ||
        cc::token_is_keyword(c, cc::KW___attribute__) ||
        cc::token_is_keyword(c, cc::KW___attribute) ||
        cc::token_at_standard_attribute(c)) {
        c->musttail_loc = a->musttail;
        return;
    }
    cc::report_error(c, a->musttail,
                     "'musttail' attribute only applies to return statements");
}

/* clang's hasSimilarType, as far as it matters here: qualifiers aside at every level */
static bool musttail_types_similar(cc::Context *c, cc::AstQualifiedType a,
                                   cc::AstQualifiedType b)
{
    a = cc::ast_type_unqualified(a);
    b = cc::ast_type_unqualified(b);
    if (a == b)
        return true;
    if (cc::type_kind(c, a) == cc::AstTypePointer &&
        cc::type_kind(c, b) == cc::AstTypePointer)
        return cc::musttail_types_similar(c, cc::type_at(c, a)->base,
                                          cc::type_at(c, b)->base);
    return cc::type_is_compatible(c, a, b);
}

static const char *musttail_ordinal_suffix(uint32_t n)
{
    if (n % 100 >= 11 && n % 100 <= 13)
        return "th";
    switch (n % 10) {
    case 1:
        return "st";
    case 2:
        return "nd";
    case 3:
        return "rd";
    default:
        return "th";
    }
}

/* the difference between the caller's and the callee's signature, as clang's note says it
   (false: none) */
static bool musttail_signature_differs(cc::Context *c,
                                       cc::AstQualifiedType caller,
                                       cc::AstQualifiedType callee, char *note,
                                       size_t capacity)
{
    const cc::Ctype *x = cc::type_at(c, caller), *y = cc::type_at(c, callee);
    std::array<char, 256> expected;

    if (!cc::musttail_types_similar(c, x->base, y->base)) {
        snprintf(expected.data(), sizeof expected, "%s",
                 cc::tyname(c, x->base));
        snprintf(note, capacity,
                 "target function has different return type ('%s' expected but "
                 "has '%s')",
                 expected.data(), cc::tyname(c, y->base));
        return true;
    }
    if (x->n != y->n) {
        snprintf(note, capacity,
                 "target function has different number of parameters (expected "
                 "%u but has %u)",
                 x->n, y->n);
        return true;
    }
    for (uint32_t i = 0; i < x->n; i++) {
        cc::AstQualifiedType p = c->types.params[x->aux + i],
                             q = c->types.params[y->aux + i];

        if (cc::musttail_types_similar(c, p, q))
            continue;
        /* (clang's "expected" here is the target's) */
        snprintf(expected.data(), sizeof expected, "%s", cc::tyname(c, q));
        snprintf(note, capacity,
                 "target function has type mismatch at %u%s parameter "
                 "(expected '%s' but has '%s')",
                 i + 1, cc::musttail_ordinal_suffix(i + 1), expected.data(),
                 cc::tyname(c, p));
        return true;
    }
    return false;
}

/* a variable with a cleanup is in scope: it would have to run after the call */
static bool musttail_cleanup_in_scope(cc::Context *c, uint32_t *loc)
{
    for (uint32_t i = c->nsstack; i-- > 0;) {
        const cc::Sym *y = &c->syms[c->sstack[i]];

        if (y->kind == cc::AstSymbolVariable && y->attrs &&
            c->attr[y->attrs].cleanup) {
            *loc = y->loc;
            return true;
        }
    }
    return false;
}

/* the operand e of a return statement with musttail at attribute_loc: checked, and its call marked */
void musttail_return_check(cc::Context *c, uint32_t e, uint32_t loc,
                           uint32_t attribute_loc)
{
    uint32_t cleanup_loc = 0;

    if (e && cc::node_is_error(c, e))
        return;
    if (e && cc::node_at(c, e)->op == cc::AstNodeBuiltin) {
        cc::report_error(
            c, loc,
            "'musttail' attribute: cannot guarantee a tail call to "
            "a builtin function");
        return;
    }
    if (!e || cc::node_at(c, e)->op != cc::AstNodeCall) {
        cc::report_error(
            c, loc,
            "'musttail' attribute requires that the return value is "
            "the result of a function call");
        return;
    }
    if (!c->fn)
        return;

    uint32_t function = cc::node_at(c, e)->a;
    cc::AstQualifiedType callee = cc::node_at(c, function)->ty;
    cc::AstQualifiedType caller = c->syms[c->fn].ty;

    if (cc::type_kind(c, callee) == cc::AstTypePointer)
        callee = cc::type_at(c, callee)->base;
    if (cc::type_kind(c, callee) != cc::AstTypeFunction)
        return;

    uint32_t flags =
        cc::type_at(c, caller)->flags | cc::type_at(c, callee)->flags;

    if (flags & cc::AstTypeFlagVariadic) {
        cc::report_error(
            c, loc,
            "'musttail' attribute may not be used with variadic functions");
        return;
    }
    if (flags & cc::AstTypeFlagNoPrototype) {
        cc::report_error(c, loc,
                         "'musttail' attribute requires that both caller and "
                         "callee functions have a prototype");
        return;
    }
    if (cc::musttail_cleanup_in_scope(c, &cleanup_loc)) {
        cc::report_error(
            c, loc, "cannot perform a tail call from this return statement");
        cc::report_note(
            c, cleanup_loc,
            "jump exits scope of variable with __attribute__((cleanup))");
        return;
    }

    uint32_t named = function, target = 0;

    while (cc::node_at(c, named)->op == cc::AstNodeCast ||
           cc::node_at(c, named)->op == cc::AstNodeDereference)
        named = cc::node_at(c, named)->a;
    if (cc::node_at(c, named)->op == cc::AstNodeVariable)
        target = cc::node_at(c, named)->a;

    std::array<char, 640> note;
    std::array<char, 256> name;

    snprintf(name.data(), sizeof name, "function");
    if (target)
        snprintf(name.data(), sizeof name, "function '%.*s'",
                 cc::identifier_length(c->syms[target].name),
                 cc::identifier_string(c->syms[target].name));
    if (target && c->syms[target].kind == cc::AstSymbolBuiltin) {
        cc::report_error(
            c, loc,
            "'musttail' attribute: cannot guarantee a tail call to "
            "a builtin function");
        return;
    }
    if (cc::func_abi(c, caller) != cc::func_abi(c, callee)) {
        cc::report_error(c, loc,
                         "cannot perform a tail call to %s because it uses an "
                         "incompatible calling convention",
                         name.data());
        cc::report_note(c, attribute_loc,
                        "tail call required by 'musttail' attribute here");
        return;
    }
    if (cc::musttail_signature_differs(c, caller, callee, note.data(),
                                       sizeof note)) {
        cc::report_error(c, loc,
                         "cannot perform a tail call to %s because its "
                         "signature is incompatible with the calling function",
                         name.data());
        if (target)
            cc::report_note(c, c->syms[target].loc, "%s", note.data());
        else
            cc::report_note(c, loc, "%s", note.data());
        cc::report_note(c, attribute_loc,
                        "tail call required by 'musttail' attribute here");
        return;
    }
    cc::node_at(c, e)->aux = cc::AstCallMusttail;
}

} // namespace cc

} // extern "C++"
