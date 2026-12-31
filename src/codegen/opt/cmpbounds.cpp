/*
 * cmpbounds.c: constant results of an integer comparison against the extreme value of its type
 * (x < INT_MIN is 0, x <= INT_MAX is 1 ...).
 *
 * em_cmpbounds(e, n, &operand) returns 0 or 1 when the comparison n is constant, else -1; operand
 * is the non-constant side, which the caller must still evaluate and discard (it may have effects).
 * Only 4- and 8-byte integers, and only at -O1 and up (cc_options.opt, not VCC_NOOPT).  em_bound_constant
 * proves a small expression pure and constant within a budget before asking the constant evaluator,
 * so enumerators and casts of them fold but nothing with a call or a volatile read is traversed.
 * Called by the shared walker (walk/expression.c), arm64's emitter.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* Prove a small integer constant expression pure before asking the existing
 * constant evaluator to interpret it. Unknown forms and a depleted budget
 * fall back to ordinary lowering; no calls or volatile reads are traversed. */
static bool em_bound_pure(cc::Unit *c, uint32_t n, unsigned *budget)
{
    const cc::Node *x = nullptr;

    if (!n || !*budget)
        return false;
    --*budget;
    x = ast_node(c, n);
    if (!codegen_type_is_integer(c, x->ty) ||
        codegen_type_is_bitint(c, x->ty) || codegen_type_size(c, x->ty) > 8)
        return false;
    switch (x->op) {
    case cc::AstNodeKind::Number:
        return true;
    case cc::AstNodeKind::Variable:
        return c->syms[x->a].kind == cc::AstSymbolKind::Enumerator;
    case cc::AstNodeKind::Cast:
        return (x->cast_kind() == cc::AstCastKind::Integer ||
                x->cast_kind() == cc::AstCastKind::Nop ||
                x->cast_kind() == cc::AstCastKind::Bool) &&
               em_bound_pure(c, x->a, budget);
    case cc::AstNodeKind::Unary:
        return (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus ||
                x->aux == lex::LexTokenTilde ||
                x->aux == lex::LexTokenExclamation) &&
               em_bound_pure(c, x->a, budget);
    case cc::AstNodeKind::Binary:
        return (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus ||
                x->aux == lex::LexTokenStar || x->aux == lex::LexTokenSlash ||
                x->aux == lex::LexTokenPercent ||
                x->aux == lex::LexTokenLessLess ||
                x->aux == lex::LexTokenGreaterGreater ||
                x->aux == lex::LexTokenAmpersand ||
                x->aux == lex::LexTokenPipe || x->aux == lex::LexTokenCaret) &&
               em_bound_pure(c, x->a, budget) && em_bound_pure(c, x->b, budget);
    default:
        return false;
    }
}

bool em_bound_constant(cc::Unit *c, uint32_t n, I128 *value)
{
    const cc::Node *x = ast_node(c, n);
    unsigned budget = 16;
    cc::Value cv{};

    if (x->op == cc::AstNodeKind::Number) {
        *value = c->ipool[x->a];
        return true;
    }
    if (x->op == cc::AstNodeKind::Variable &&
        c->syms[x->a].kind == cc::AstSymbolKind::Enumerator) {
        *value = c->syms[x->a].val;
        return true;
    }
    if ((x->op != cc::AstNodeKind::Cast && x->op != cc::AstNodeKind::Unary &&
         x->op != cc::AstNodeKind::Binary) ||
        !em_bound_pure(c, n, &budget) || !cc::eval(c, n, &cv) ||
        cv.kind != cc::ValueKind::Integer)
        return false;
    *value = cv.i;
    return true;
}

int em_cmpbounds(CodegenContext *e, uint32_t n, uint32_t *operand)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n), *a = nullptr, *b = nullptr;
    int op = 0;
    I128 v = 0, min = 0, max = 0;
    uint64_t sz = 0;

    if (!e->unit->options->opt || e->unit->cleanups_disabled ||
        x->op != cc::AstNodeKind::Binary)
        return -1;
    op = x->aux;
    if (op != lex::LexTokenLess && op != lex::LexTokenLessEqual &&
        op != lex::LexTokenGreater && op != lex::LexTokenGreaterEqual)
        return -1;
    a = ast_node(c, x->a);
    b = ast_node(c, x->b);
    if (cc::ast_type_unqualified(a->ty) != cc::ast_type_unqualified(b->ty) ||
        !codegen_type_is_integer(c, a->ty) || codegen_type_is_bitint(c, a->ty))
        return -1;
    sz = codegen_type_size(c, a->ty);
    if (sz != 4 && sz != 8)
        return -1;
    if (em_bound_constant(c, x->b, &v)) {
        *operand = x->a;
    } else if (em_bound_constant(c, x->a, &v)) {
        *operand = x->b;
        if (op == lex::LexTokenLess) {
            op = lex::LexTokenGreater;
        } else if (op == lex::LexTokenLessEqual) {
            op = lex::LexTokenGreaterEqual;
        } else if (op == lex::LexTokenGreater) {
            op = lex::LexTokenLess;
        } else {
            op = lex::LexTokenLessEqual;
        }
    } else {
        return -1;
    }
    v = codegen_integer_truncate(c, v, a->ty);
    if (codegen_type_is_signed(c, a->ty)) {
        min = -(static_cast<I128>(1) << (sz * 8 - 1));
        max = (static_cast<I128>(1) << (sz * 8 - 1)) - 1;
    } else {
        min = 0;
        max = static_cast<I128>((static_cast<U128>(1) << (sz * 8)) - 1);
    }
    if (v == min &&
        (op == lex::LexTokenLess || op == lex::LexTokenGreaterEqual))
        return op == lex::LexTokenGreaterEqual;
    if (v == max &&
        (op == lex::LexTokenGreater || op == lex::LexTokenLessEqual))
        return op == lex::LexTokenLessEqual;
    return -1;
}
} // namespace codegen

} // extern "C++"
