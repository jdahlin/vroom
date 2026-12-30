/*
 * repeated.c: identities for two reads of the same plain local integer: x - x, x ^ x, x == x,
 * x < x and the like.
 *
 * em_repeated_integer(e, n) returns an EM_ID_* recipe (the result is zero, true, or unknown).  Only
 * for an ordinary automatic variable of 1 to 8 bytes: not static or extern, address never taken, not
 * volatile or atomic, no asm name.  Anything that another thread or a signal handler could change
 * is excluded by those rules.  -O1 and up.  Used by the shared walker and arm64's expression code.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

int em_repeated_integer(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n), *a = nullptr, *b = nullptr;
    const cc::Sym *s = nullptr;
    cc::AstQualifiedType t = 0;
    uint64_t size = 0;

    if (!e->unit->options->opt || e->unit->cleanups_disabled ||
        x->op != cc::AstNodeKind::Binary ||
        (x->aux != lex::LexTokenMinus && x->aux != lex::LexTokenCaret &&
         x->aux != lex::LexTokenAmpersand && x->aux != lex::LexTokenPipe &&
         x->aux != lex::LexTokenEqualEqual &&
         x->aux != lex::LexTokenExclamationEqual &&
         x->aux != lex::LexTokenLess && x->aux != lex::LexTokenGreater &&
         x->aux != lex::LexTokenLessEqual &&
         x->aux != lex::LexTokenGreaterEqual))
        return EmIdNone;
    a = ast_node(c, x->a);
    b = ast_node(c, x->b);
    if (a->op != cc::AstNodeKind::Variable ||
        b->op != cc::AstNodeKind::Variable || a->a != b->a ||
        cc::ast_type_unqualified(a->ty) != cc::ast_type_unqualified(b->ty) ||
        !codegen_type_is_integer(c, a->ty) || codegen_type_is_bitint(c, a->ty))
        return EmIdNone;
    s = &c->syms[a->a];
    t = s->ty;
    size = codegen_type_size(c, t);
    if (!codegen_symbol_is_local_variable(c, a->a) ||
        s->kind != cc::AstSymbolKind::Variable ||
        s->sc == cc::AstStorageClass::Static ||
        s->sc == cc::AstStorageClass::Extern ||
        (s->flags & cc::AstSymbolFlagAddressTaken) ||
        (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) ||
        (ast_type(c, t)->flags & cc::AstTypeFlagAtomic) || !size || size > 8 ||
        codegen_symbol_attributes(c, a->a)->asmname)
        return EmIdNone;
    switch (x->aux) {
    case lex::LexTokenMinus:
    case lex::LexTokenCaret:
    case lex::LexTokenExclamationEqual:
    case lex::LexTokenLess:
    case lex::LexTokenGreater:
        return EmIdZero;
    case lex::LexTokenEqualEqual:
    case lex::LexTokenLessEqual:
    case lex::LexTokenGreaterEqual:
        return EmIdTrue;
    default:
        return EmIdLeft;
    }
}
} // namespace codegen

} // extern "C++"
