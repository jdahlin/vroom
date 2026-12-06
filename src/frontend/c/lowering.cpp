/* vcc front end: helpers that lowering of complex, wide atomics and _BitInt casts build AST with */
#include <array>
#include "cc-internal.h"

namespace cc
{

CC_PRIVATE uint32_t lowering_zero(cc::Context *c, cc::ast_qualified_type t,
                                  uint32_t loc)
{
    if (cc::type_is_float(c, t)) {
        return cc::node_float_new(c, 0, AST_QUALIFIED_TYPE_UNQUALIFIED(t), loc);
    } else {
        return cc::node_integer_new(c, 0, AST_QUALIFIED_TYPE_UNQUALIFIED(t),
                                    loc);
    }
}

/* evaluating n twice is the same as once (and cheap) */
CC_PRIVATE bool lowering_is_pure(cc::Context *c, uint32_t n, int d)
{
    const cc::node *x = AST_NODE(n);

    if (d > 8)
        return false;
    switch (x->op) {
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_FLOAT_NUMBER:
        return true;
    case cc::AST_NODE_BUILTIN: {
        cc::Value v;

        return cc::eval(c, n, &v) &&
               (v.kind == cc::CC_VALUE_INTEGER || v.kind == cc::CC_VALUE_FLOAT);
    }
    case cc::AST_NODE_VARIABLE:
        return !(AST_QUALIFIED_TYPE_QUALIFIERS(x->ty) &
                 cc::AST_QUALIFIER_VOLATILE);
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_DEREFERENCE:
        return !(AST_QUALIFIED_TYPE_QUALIFIERS(x->ty) &
                 cc::AST_QUALIFIER_VOLATILE) &&
               cc::lowering_is_pure(c, x->a, d + 1);
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_COMPLEX:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_COMMA:
        return cc::lowering_is_pure(c, x->a, d + 1) &&
               cc::lowering_is_pure(c, x->b, d + 1);
    default:
        return false;
    }
}

/* n, or a temporary holding it (*pre: the assignment to run first) */
CC_PRIVATE uint32_t lowering_once(cc::Context *c, uint32_t n, uint32_t *pre)
{
    *pre = 0;
    /* A constant conditional must not acquire an automatic temporary merely
	   because its selected complex value will be used twice. */
    if (AST_NODE(n)->op == cc::AST_NODE_CONDITIONAL &&
        cc::lowering_is_pure(c, AST_NODE(n)->a, 0)) {
        cc::Value cv;
        if (cc::eval(c, AST_NODE(n)->a, &cv) &&
            (cv.kind == cc::CC_VALUE_INTEGER ||
             cv.kind == cc::CC_VALUE_FLOAT)) {
            bool yes;
            if (cv.kind == cc::CC_VALUE_INTEGER) {
                yes = cv.i != 0;
            } else if (cv.ld) {
                yes = common::softfloat_is_nonzero(cv.q);
            } else {
                yes = cv.f != 0;
            }
            uint32_t selected_2;
            if (yes) {
                if (AST_NODE(n)->b) {
                    selected_2 = AST_NODE(n)->b;
                } else {
                    selected_2 = AST_NODE(n)->a;
                }
            } else {
                selected_2 = AST_NODE(n)->c;
            }
            return cc::lowering_once(c, selected_2, pre);
        }
    }
    if (cc::lowering_is_pure(c, n, 0))
        return n;
    return cc::lowering_save(c, n, pre);
}

CC_PRIVATE uint32_t lowering_save(cc::Context *c, uint32_t n, uint32_t *pre)
{
    cc::ast_qualified_type t = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(n)->ty);
    uint32_t s, v;

    s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, t, AST_NODE(n)->loc);
    c->syms[s].sc = cc::AST_STORAGE_AUTO;
    v = cc::node_new(c, cc::AST_NODE_VARIABLE, t, AST_NODE(n)->loc);
    AST_NODE(v)->a = s;
    AST_NODE(v)->flags = cc::AST_NODE_FLAG_LVALUE;
    *pre = cc::node_new_operands(c, cc::AST_NODE_ASSIGN, t, AST_NODE(n)->loc, v,
                                 n);
    return v;
}

CC_PRIVATE uint32_t lowering_sequence(cc::Context *c, uint32_t pre, uint32_t n)
{
    if (pre) {
        return cc::node_new_operands(c, cc::AST_NODE_COMMA, AST_NODE(n)->ty,
                                     AST_NODE(n)->loc, pre, n);
    } else {
        return n;
    }
}

/* a condition: complex values test both parts */
CC_PRIVATE uint32_t condition_scalar(cc::Context *c, uint32_t n,
                                     const char *what)
{
    if (cc::type_is_complex(c, AST_NODE(n)->ty))
        return cc::complex_to_bool(c, n);
    cc::node_require_scalar(c, n, what);
    return n;
}

CC_PRIVATE uint32_t neg(cc::Context *c, uint32_t n)
{
    uint32_t r =
        cc::node_new(c, cc::AST_NODE_UNARY, AST_NODE(n)->ty, AST_NODE(n)->loc);

    AST_NODE(r)->aux = lex::LEX_TOKEN_MINUS;
    AST_NODE(r)->a = n;
    return r;
}

/* "invalid operands to binary expression ('L' and 'R')", ranges on both */
CC_PRIVATE void operands_invalid_report(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc)
{
    std::array<pp::diag_span, 2> s = {cc::node_range(c, l),
                                      cc::node_range(c, r)};

    if ((AST_NODE(l)->flags | AST_NODE(r)->flags) & cc::AST_NODE_FLAG_ERROR)
        return;
    c->dms = cc::punctuator_spelling(op);
    cc::report(c, "error", loc, s.data(), 2, nullptr, 0,
               "invalid operands to binary expression ('%s' and '%s')",
               cc::tyname(c, AST_NODE(l)->ty), cc::tyname(c, AST_NODE(r)->ty));
}

} // namespace cc
