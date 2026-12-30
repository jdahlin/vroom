/* vcc front end: AST node constructors */
module;

#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- nodes ---------------- */

uint32_t node_new(Context *c, AstNodeKind op, AstQualifiedType ty, uint32_t loc)
{
    uint32_t i = c->nnode++;
    Node *n = &c->nodes[i];

    memset(n, 0, sizeof(*n));
    n->op = op;
    n->ty = ty;
    n->loc = loc;
    return i;
}

/* the character range of n for a diagnostic (implicit conversions: their operand's) */
diag::Span node_range_bare(Context *c, uint32_t n)
{
    while (n && !c->span[n].e && node_at(c, n)->op == AstNodeKind::Cast &&
           node_at(c, n)->a)
        n = node_at(c, n)->a;
    if (!n)
        return VCC_LITERAL(diag::Span, 0, 0);
    if (!c->span[n].e)
        return VCC_LITERAL(diag::Span, node_at(c, n)->loc,
                           pp::token_end_find(c->p, node_at(c, n)->loc));
    return VCC_LITERAL(diag::Span, c->span[n].b,
                       pp::token_end_find(c->p, c->span[n].e));
}

/* ... with its outermost parentheses (clang's ParenExpr) */
diag::Span node_range(Context *c, uint32_t n)
{

    while (n && !c->span[n].e && node_at(c, n)->op == AstNodeKind::Cast &&
           node_at(c, n)->a)
        n = node_at(c, n)->a;
    diag::Span r = node_range_bare(c, n);
    if (n && (c->paren[n].l || c->paren[n].r)) {
        uint32_t e =
            (c->span[n].e ? c->span[n].e : node_at(c, n)->loc) + c->paren[n].r;

        r.b -= c->paren[n].l, r.e = pp::token_end_find(c->p, e);
    }
    return r;
}

uint32_t node_new_operands(Context *c, AstNodeKind op, AstQualifiedType ty,
                           uint32_t loc, uint32_t a, uint32_t b)
{
    uint32_t i = node_new(c, op, ty, loc);

    c->nodes[i].a = a;
    c->nodes[i].b = b;
    return i;
}

void id_list_init(Context *c, IdList *v)
{
    *v = IdList(
        common::InlineAllocator<64, HeapTableAllocator>(HeapTableAllocator{c}));
}

void id_list_append(IdList *v, uint32_t x)
{
    v->push_back(x);
}

uint32_t id_list_freeze(Context *c, const IdList *v)
{
    uint32_t at = c->nlist, *d = &c->lists[at];

    /* 16-byte blocks, inline: a list has room for n rounded up to 8 (vector_capacity),
	   and c->lists past nlist is unused (reserved) */
    for (uint32_t i = 0; i < v->size(); i += 4)
        memcpy(d + i, v->data() + i, 16);
    c->nlist += v->size();
    return at;
}

uint32_t node_integer_new(Context *c, I128 v, AstQualifiedType ty, uint32_t loc)
{
    if (type_is_bitint(c, ty))
        return bitint_node_new_integer(c, v, ty, loc);
    uint32_t n = node_new(c, AstNodeKind::Number, ty, loc);

    c->ipool[c->nipool] = v;
    c->nodes[n].a = c->nipool++;
    return n;
}

/* stands in for an expression already diagnosed: operators on it say nothing more
   (clang's invalid expressions); an int 0 lvalue, so a constant and assignable */
uint32_t node_error_new(Context *c, uint32_t loc)
{
    uint32_t n = node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);

    c->nodes[n].flags |= AstNodeFlagError | AstNodeFlagLvalue;
    report_delayed_bug(c, loc, "an error node without an error");
    return n;
}

uint32_t node_float_new(Context *c, double v, AstQualifiedType ty, uint32_t loc)
{
    uint32_t n = node_new(c, AstNodeKind::FloatNumber, ty, loc);

    c->fpool[c->nfpool] = v;
    c->nodes[n].a = c->nfpool++;
    if (type_is_float128(c, ty))
        float_pool_append_float128(c, common::softfloat_of_double(v));
    return n;
}

/* a 16-byte long double constant from its bits */
uint32_t node_float128_new(Context *c, U128 q, AstQualifiedType ty,
                           uint32_t loc)
{
    uint32_t n = node_new(c, AstNodeKind::FloatNumber, ty, loc);

    c->fpool[c->nfpool] = common::softfloat_to_double(q);
    c->nodes[n].a = c->nfpool++;
    float_pool_append_float128(c, q);
    return n;
}

uint32_t node_binary_new(Context *c, int op, AstQualifiedType ty, uint32_t a,
                         uint32_t b, uint32_t loc)
{
    uint32_t r = node_new_operands(c, AstNodeKind::Binary, ty, loc, a, b);

    node_at(c, r)->aux = static_cast<uint16_t>(op);
    return r;
}

} // namespace cc

} // extern "C++"
