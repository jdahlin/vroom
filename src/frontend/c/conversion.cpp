/* vcc front end: implicit conversions: casts, decay, promotion, rvalues and lvalue checks */
#include "common/literal.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

/* a floating constant to an integer: folded, as clang does (the kernel has no FP code); UINT32_MAX: not constant */
static __attribute__((noinline)) uint32_t conversion_float_to_integer_fold(
    cc::Context *c, uint32_t n, cc::ast_qualified_type to)
{
    cc::Value v;

    if (!cc::type_is_bitint(c, to) && cc::constant_eval(c, n, &v) &&
        v.kind == cc::CC_VALUE_FLOAT && v.f > -9.3e18 && v.f < 1.8e19) {
        u128 q;
        if (v.ld) {
            q = v.q;
        } else {
            q = common::softfloat_of_double(v.f);
        }
        int bits = static_cast<int>(cc::type_integer_bits(c, to));
        bool sg = cc::type_is_signed(c, to);
        i128 i = common::softfloat_to_integer_saturating(q, 128, true);

        /* in range only: out of range is undefined, and eval saturates as clang */
        if (i == common::softfloat_to_integer_saturating(q, bits, sg) ||
            AST_TYPE_KIND(c, to) == cc::AST_TYPE_BOOL)
            return cc::node_integer_new(c, cc::constant_truncate(c, i, to), to,
                                        AST_NODE(n)->loc);
    }
    return UINT32_MAX;
}

CC_PRIVATE uint32_t cast_insert(cc::Context *c, uint32_t n,
                                cc::ast_qualified_type to, int kind)
{
    uint32_t r;

    if ((kind == cc::AST_CAST_FLOAT_TO_INTEGER) &&
        (r = cc::conversion_float_to_integer_fold(c, n, to)) != UINT32_MAX)
        [[unlikely]]
        return r;
    r = cc::node_new(c, cc::AST_NODE_CAST, to, AST_NODE(n)->loc);

    AST_NODE(r)->a = n;
    AST_NODE(r)->aux = static_cast<uint16_t>(kind);
    r = cc::bitint_node_fold(c, r);
    if (AST_NODE(r)->op == cc::AST_NODE_CAST &&
        ((kind == cc::AST_CAST_INTEGER_TO_FLOAT &&
          cc::type_is_bitint(c, AST_NODE(n)->ty)) ||
         (kind == cc::AST_CAST_FLOAT_TO_INTEGER &&
          cc::type_is_bitint(c, to)))) {
        cc::Value v;
        if (cc::constant_eval(c, r, &v) && v.kind == cc::CC_VALUE_FLOAT) {
            /* Keep the original cast for constant-expression grammar checks.
			 * The emitter uses its already rounded floating value. */
            AST_NODE(r)->c =
                v.ld ? cc::node_float128_new(c, v.q, to, AST_NODE(n)->loc)
                     : cc::node_float_new(c, v.f, to, AST_NODE(n)->loc);
        } else {
            if (CC_X86_64(c) || c->o->target == pp::PP_LINUX_AARCH64)
                return cc::bitint_float_cast_build(c, n, to);
        }
    }
    return r;
}

CC_PRIVATE __attribute__((noinline)) uint32_t conversion_decay_slow(
    cc::Context *c, uint32_t n, cc::ast_qualified_type t, int k)
{
    if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC) {
        if ((AST_NODE(n)->flags & cc::AST_NODE_FLAG_LVALUE) &&
            cc::atomic_wide_type_is_wide(c, t))
            return cc::atomic_wide_load_build(c, n);
        return cc::cast_insert(
            c, n, AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t)),
            cc::AST_CAST_NOP);
    }
    if (k == cc::AST_TYPE_ARRAY)
        return cc::cast_insert(c, n, cc::type_pointer(c, AST_TYPE(c, t)->base),
                               cc::AST_CAST_ARRAY_DECAY);
    return cc::cast_insert(
        c, n, cc::type_pointer(c, AST_QUALIFIED_TYPE_UNQUALIFIED(t)),
        cc::AST_CAST_FUNCTION_DECAY);
}

CC_PRIVATE const cc::field *node_bitfield(cc::Context *c, uint32_t n)
{
    const cc::node *x = AST_NODE(n);

    if (x->op == cc::AST_NODE_MEMBER && (x->flags & cc::AST_NODE_FLAG_BITFIELD))
        return cc::node_member_field(c, x);
    return nullptr;
}

/* Some non-lvalue expressions retain bit-field width for integer
 * promotion. This is separate from cc_node_bitfield: sizeof/typeof may inspect
 * assignment, comma and prefix-increment results. Postfix results instead
 * have the ordinary declared type, as do explicit casts. */
static const cc::field *conversion_promotion_bitfield(cc::Context *c,
                                                      uint32_t n)
{
    for (;;) {
        const cc::node *x = AST_NODE(n);
        if (x->op == cc::AST_NODE_COMMA)
            n = x->b;
        else if (x->op == cc::AST_NODE_ASSIGN ||
                 x->op == cc::AST_NODE_PRE_INCREMENT ||
                 x->op == cc::AST_NODE_PRE_DECREMENT)
            n = x->a;
        else
            return cc::node_bitfield(c, n);
    }
}

/* the type of n as an rvalue after integer promotion (bit-fields included) */
CC_PRIVATE cc::ast_qualified_type node_promoted_type(cc::Context *c, uint32_t n)
{
    cc::ast_qualified_type t = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(n)->ty);
    const cc::field *f = cc::conversion_promotion_bitfield(c, n);

    if (f && cc::type_is_integer(c, t) &&
        AST_TYPE_KIND(c, t) != cc::AST_TYPE_BOOL && !AST_TYPE(c, t)->n) {
        if (f->width < 32)
            return cc::type_basic(cc::AST_TYPE_INT);
        if (f->width == 32 && cc::type_rank(c, t) <= 4) {
            if (cc::type_is_signed(c, t)) {
                return cc::type_basic(cc::AST_TYPE_INT);
            } else {
                return cc::type_basic(cc::AST_TYPE_UNSIGNED_INT);
            }
        }
        return AST_QUALIFIED_TYPE(AST_TYPE(c, t)->canon, 0);
    }
    if (cc::type_is_integer(c, t))
        return cc::type_promote(c, t);
    return t;
}

CC_PRIVATE int conversion_cast_kind(cc::Context *c, cc::ast_qualified_type from,
                                    cc::ast_qualified_type to, uint32_t n)
{
    int fk = AST_TYPE_KIND(c, from), tk = AST_TYPE_KIND(c, to);

    if (tk == cc::AST_TYPE_VOID)
        return cc::AST_CAST_VOID;
    if (tk == cc::AST_TYPE_BOOL) {
        if (fk == cc::AST_TYPE_BOOL) {
            return cc::AST_CAST_NOP;
        } else {
            return cc::AST_CAST_BOOL;
        }
    }
    if (cc::type_kind_is_integer(tk) || tk == cc::AST_TYPE_ENUM) {
        if (cc::type_kind_is_integer(fk) || fk == cc::AST_TYPE_ENUM) {
            if (cc::type_size(c, from) == cc::type_size(c, to)) {
                return cc::AST_CAST_NOP;
            } else {
                return cc::AST_CAST_INTEGER;
            }
        }
        if (cc::type_kind_is_float(fk))
            return cc::AST_CAST_FLOAT_TO_INTEGER;
        if (fk == cc::AST_TYPE_POINTER)
            return cc::AST_CAST_POINTER_TO_INTEGER;
        return -1;
    }
    if (cc::type_kind_is_float(tk)) {
        if (cc::type_kind_is_integer(fk) || fk == cc::AST_TYPE_ENUM)
            return cc::AST_CAST_INTEGER_TO_FLOAT;
        if (cc::type_kind_is_float(fk))
            return cc::AST_CAST_FLOAT_TO_FLOAT;
        return -1;
    }
    if (tk == cc::AST_TYPE_POINTER) {
        if (fk == cc::AST_TYPE_POINTER)
            return cc::AST_CAST_POINTER_TO_POINTER;
        if (cc::type_kind_is_integer(fk) || fk == cc::AST_TYPE_ENUM) {
            if (n && cc::expression_is_null_pointer_constant(c, n)) {
                return cc::AST_CAST_NULL_POINTER;
            } else {
                return cc::AST_CAST_INTEGER_TO_POINTER;
            }
        }
        return -1;
    }
    if ((tk == cc::AST_TYPE_STRUCT || tk == cc::AST_TYPE_UNION) &&
        cc::type_is_compatible(c, cc::type_unatomic(c, from),
                               cc::type_unatomic(c, to)))
        return cc::AST_CAST_NOP;
    /* vectors of one size convert lane-agnostically (clang's lax integer vector conversions) */
    if (tk == cc::AST_TYPE_VECTOR && fk == cc::AST_TYPE_VECTOR &&
        AST_TYPE(c, to)->size == AST_TYPE(c, from)->size) {
        if ((cc::type_is_bool_vector(c, to) ||
             cc::type_is_bool_vector(c, from)) &&
            !cc::type_is_compatible(c, to, from))
            return -1;
        return cc::AST_CAST_NOP;
    }
    return -1;
}

/* is union type u a valid target for n (transparent unions, GNU casts to union) */
CC_PRIVATE bool conversion_is_union_target(cc::Context *c,
                                           cc::ast_qualified_type u, uint32_t n)
{
    const cc::tag *r = &c->tags[AST_TYPE(c, u)->aux];
    cc::ast_qualified_type from = AST_NODE(n)->ty;

    for (const auto &entry : r->fields_range()) {
        cc::ast_qualified_type ft = entry.ty;

        if (cc::type_is_compatible(c, ft, from))
            return true;
        if (cc::type_is_pointer(c, ft) &&
            (cc::type_is_pointer(c, from) ||
             cc::expression_is_null_pointer_constant(c, n)))
            return true;
    }
    return false;
}

/* an expression that changes something (for sizes evaluated only for their effects) */
CC_PRIVATE bool expression_has_side_effects(cc::Context *c, uint32_t n)
{
    const cc::node *x;

    if (!n)
        return false;
    x = AST_NODE(n);
    switch (x->op) {
    case cc::AST_NODE_CALL:
    case cc::AST_NODE_ASSIGN:
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
    case cc::AST_NODE_STATEMENT_EXPRESSION:
    case cc::AST_NODE_VA_ARG:
        return true;
    case cc::AST_NODE_BUILTIN:
        if (!cc::builtin_is_pure(x->aux))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::expression_has_side_effects(c, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_ADDRESS:
    case cc::AST_NODE_DEREFERENCE:
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_SIZEOF_VLA:
        return cc::expression_has_side_effects(c, x->a);
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_COMPLEX:
        return cc::expression_has_side_effects(c, x->a) ||
               cc::expression_has_side_effects(c, x->b);
    case cc::AST_NODE_CONDITIONAL:
        return cc::expression_has_side_effects(c, x->a) ||
               cc::expression_has_side_effects(c, x->b) ||
               cc::expression_has_side_effects(c, x->c);
    default:
        return false;
    }
}

/* convert for an initialization, argument, return or assignment at loc */
CC_PRIVATE uint32_t conversion_apply_as(cc::Context *c, uint32_t n,
                                        cc::ast_qualified_type to, int what,
                                        uint32_t loc)
{
    uint8_t sw = c->cv_what;
    uint32_t sl = c->cv_loc;

    c->cv_what = static_cast<uint8_t>(what), c->cv_loc = loc;
    if ((c->constexpr_init && what == cc::CC_CONVERSION_CONTEXT_INITIALIZER) &&
        !AST_NODE_IS_ERROR(n)) [[unlikely]]
        cc::constexpr_conversion_check(c, n, to);
    if (what) {
        n = cc::conversion_check(c, n, to);
        if (!(AST_NODE(n)->flags & cc::AST_NODE_FLAG_ERROR))
            cc::conversion_constant_check(c, n, to);
    }
    n = cc::conversion_apply(c, n, to);
    c->cv_what = sw, c->cv_loc = sl;
    return n;
}

CC_PRIVATE __attribute__((noinline)) uint32_t
conversion_apply_slow(cc::Context *c, uint32_t n, cc::ast_qualified_type to)
{
    cc::ast_qualified_type from = AST_NODE(n)->ty;
    int k;

    if (cc::type_is_complex(c, to) &&
        (cc::type_is_arithmetic(c, from) || cc::type_is_complex(c, from)))
        return cc::complex_convert(c, n, to);
    if (cc::type_is_complex(c, from) &&
        AST_TYPE_KIND(c, to) == cc::AST_TYPE_BOOL)
        return cc::complex_to_bool(c, n);
    if (cc::type_is_complex(c, from) &&
        cc::type_is_arithmetic(c, to)) /* the real part */
        return cc::conversion_apply(
            c, cc::node_rvalue(c, cc::complex_part(c, n, 0)), to);
    k = cc::conversion_cast_kind(c, from, to, n);
    if (k < 0 && cc::type_is_vector(c, to) && AST_TYPE(c, to)->ext &&
        cc::type_is_arithmetic(c, from) && !cc::type_is_complex(c, from))
        /* clang: a scalar converts to an ext_vector_type by splatting */
        return cc::cast_insert(
            c, cc::conversion_apply(c, n, AST_TYPE(c, to)->base),
            AST_QUALIFIED_TYPE_UNQUALIFIED(to), cc::AST_CAST_SPLAT);
    if (k < 0) {
        if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_UNION &&
            cc::conversion_is_union_target(c, to, n))
            return cc::cast_insert(c, n, to, cc::AST_CAST_UNION);
        cc::conversion_invalid_report(c, n, to);
        return n;
    }
    return cc::cast_insert(c, n, to, k);
}

static __attribute__((noinline)) uint32_t node_rvalue_promote(cc::Context *c,
                                                              uint32_t n)
{
    {
        cc::ast_qualified_type p = cc::node_promoted_type(c, n);

        if (p != AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(n)->ty) ||
            cc::node_bitfield(c, n))
            return cc::cast_insert(
                c, n, p,
                cc::type_size(c, p) == cc::type_size(c, AST_NODE(n)->ty) &&
                        !cc::node_bitfield(c, n)
                    ? cc::AST_CAST_NOP
                    : cc::AST_CAST_INTEGER);
    }
    return n;
}

/* value of n as an rvalue of its promoted type */
CC_PRIVATE uint32_t node_rvalue(cc::Context *c, uint32_t n)
{
    const cc::node *x;
    const cc::ctype *t;

    n = cc::conversion_decay(c, n);
    x = AST_NODE(n), t = AST_TYPE(c, x->ty);
    /* int and wider, not a bit-field: already promoted */
    if (t->kind >= cc::AST_TYPE_INT && t->kind <= cc::AST_TYPE_UINT128 &&
        t->canon == AST_QUALIFIED_TYPE_INDEX(x->ty) &&
        !cc::conversion_promotion_bitfield(c, n))
        return n;
    if (!cc::type_kind_is_integer(t->kind) && t->kind != cc::AST_TYPE_ENUM)
        return n;
    return cc::node_rvalue_promote(c, n);
}

CC_PRIVATE void node_require_scalar(cc::Context *c, uint32_t n,
                                    const char *what)
{
    if (!cc::type_is_scalar(c, AST_NODE(n)->ty))
        cc::report_error(c, AST_NODE(n)->loc, "%s requires a scalar operand",
                         what);
}

/* n is assigned (or incremented) by the operator at loc */
CC_PRIVATE bool node_require_lvalue(cc::Context *c, uint32_t n, uint32_t loc)
{
    pp::diag_span
        r; /* the operand's range, for the diagnostics only (pp_token_end_find is not free) */

    if (!(AST_NODE(n)->flags & cc::AST_NODE_FLAG_LVALUE)) {
        r = cc::node_range(c, n);
        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "expression is not assignable");
        return false;
    }
    if (AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(n)->ty) &
        cc::AST_QUALIFIER_CONST) {
        r = cc::node_range(c, n);
        if (AST_NODE(n)->op == cc::AST_NODE_VARIABLE) {
            const cc::sym *v = &c->syms[AST_NODE(n)->a];
            pp::diag_span vr = {.b = v->plb,
                                .e = pp::token_end_find(c->p, v->ple)};

            if (!v->ple)
                vr = VCC_LITERAL(pp::diag_span, v->loc, v->loc);
            cc::report(
                c, "error", loc, &r, 1, nullptr, 0,
                "cannot assign to variable '%.*s' with const-qualified type "
                "'%s'",
                CC_IDENTIFIER(v->name), cc::tyname(c, AST_NODE(n)->ty));
            cc::report(c, "note", v->loc, &vr, 1, nullptr, 0,
                       "variable '%.*s' declared const here",
                       CC_IDENTIFIER(v->name));
        } else {
            cc::report(c, "error", loc, &r, 1, nullptr, 0,
                       "read-only variable is not assignable");
        }
        return false;
    }
    return true;
}

} // namespace cc
