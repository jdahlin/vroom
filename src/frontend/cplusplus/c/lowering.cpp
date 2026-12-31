/* vcc front end: helpers that lowering of complex, wide atomics and _BitInt casts build AST with */
module;

#include <array>
#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

uint32_t lowering_zero(Context *c, AstQualifiedType t, uint32_t loc)
{
    if (type_is_float(c, t)) {
        return node_float_new(c, 0, ast_type_unqualified(t), loc);
    }
    return node_integer_new(c, 0, ast_type_unqualified(t), loc);
}

/* evaluating n twice is the same as once (and cheap) */
bool lowering_is_pure(Context *c, uint32_t n, int d)
{
    const Node *x = node_at(c, n);

    if (d > 8)
        return false;
    switch (x->op) {
    case AstNodeKind::Number:
    case AstNodeKind::FloatNumber:
        return true;
    case AstNodeKind::Builtin: {
        Value v{};

        return eval(c, n, &v) &&
               (v.kind == ValueKind::Integer || v.kind == ValueKind::Float);
    }
    case AstNodeKind::Variable:
        return !(ast_type_qualifiers(x->ty) & AstQualifierVolatile);
    case AstNodeKind::Member:
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
    case AstNodeKind::Dereference:
        return !(ast_type_qualifiers(x->ty) & AstQualifierVolatile) &&
               lowering_is_pure(c, x->a, d + 1);
    case AstNodeKind::Binary:
    case AstNodeKind::Index:
    case AstNodeKind::Complex:
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
    case AstNodeKind::Comma:
        return lowering_is_pure(c, x->a, d + 1) &&
               lowering_is_pure(c, x->b, d + 1);
    default:
        return false;
    }
}

/* n, or a temporary holding it (*pre: the assignment to run first) */
uint32_t lowering_once(Context *c, uint32_t n, uint32_t *pre)
{
    *pre = 0;
    /* A constant conditional must not acquire an automatic temporary merely
	   because its selected complex value will be used twice. */
    if (node_at(c, n)->op == AstNodeKind::Conditional &&
        lowering_is_pure(c, node_at(c, n)->a, 0)) {
        Value cv{};
        if (eval(c, node_at(c, n)->a, &cv) &&
            (cv.kind == ValueKind::Integer || cv.kind == ValueKind::Float)) {
            bool yes = cv.kind == ValueKind::Integer ? cv.i != 0
                       : cv.ld ? common::softfloat_is_nonzero(cv.q)
                               : cv.f != 0;
            uint32_t selected_2 = 0;
            if (yes) {
                if (node_at(c, n)->b) {
                    selected_2 = node_at(c, n)->b;
                } else {
                    selected_2 = node_at(c, n)->a;
                }
            } else {
                selected_2 = node_at(c, n)->c;
            }
            return lowering_once(c, selected_2, pre);
        }
    }
    if (lowering_is_pure(c, n, 0))
        return n;
    return lowering_save(c, n, pre);
}

uint32_t lowering_save(Context *c, uint32_t n, uint32_t *pre)
{
    AstQualifiedType t = ast_type_unqualified(node_at(c, n)->ty);
    uint32_t s = 0, v = 0;

    s = symbol_new(c, AstSymbolKind::Variable, 0, t, node_at(c, n)->loc);
    c->syms[s].sc = AstStorageClass::Auto;
    v = node_new(c, AstNodeKind::Variable, t, node_at(c, n)->loc);
    node_at(c, v)->a = s;
    node_at(c, v)->flags = AstNodeFlagLvalue;
    *pre =
        node_new_operands(c, AstNodeKind::Assign, t, node_at(c, n)->loc, v, n);
    return v;
}

uint32_t lowering_sequence(Context *c, uint32_t pre, uint32_t n)
{
    if (pre) {
        return node_new_operands(c, AstNodeKind::Comma, node_at(c, n)->ty,
                                 node_at(c, n)->loc, pre, n);
    }
    return n;
}

/* a condition: complex values test both parts */
uint32_t condition_scalar(Context *c, uint32_t n, const char *what)
{
    if (type_is_complex(c, node_at(c, n)->ty))
        return complex_to_bool(c, n);
    node_require_scalar(c, n, what);
    return n;
}

uint32_t neg(Context *c, uint32_t n)
{
    uint32_t r =
        node_new(c, AstNodeKind::Unary, node_at(c, n)->ty, node_at(c, n)->loc);

    node_at(c, r)->aux = lex::LexTokenMinus;
    node_at(c, r)->a = n;
    return r;
}

/* "invalid operands to binary expression ('L' and 'R')", ranges on both */
void operands_invalid_report(Context *c, int op, uint32_t l, uint32_t r,
                             uint32_t loc)
{
    std::array<diag::Span, 2> s = {node_range(c, l), node_range(c, r)};

    if ((node_at(c, l)->flags | node_at(c, r)->flags) & AstNodeFlagError)
        return;
    c->dms = punctuator_spelling(op);
    report(c, "error", loc, s, {},
           "invalid operands to binary expression ('%s' and '%s')",
           tyname(c, node_at(c, l)->ty), tyname(c, node_at(c, r)->ty));
}

} // namespace cc

} // extern "C++"
