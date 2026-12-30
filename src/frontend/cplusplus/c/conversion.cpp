/* vcc front end: implicit conversions: casts, decay, promotion, rvalues and lvalue checks */
module;

#include <stdint.h>
#include "common/attributes.h"
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* a floating constant to an integer: folded, as clang does (the kernel has no FP code); UINT32_MAX: not constant */
static VNOINLINE uint32_t conversion_float_to_integer_fold(
    cc::Context *c, uint32_t n, cc::AstQualifiedType to)
{
    cc::Value v{};

    if (!cc::type_is_bitint(c, to) && cc::constant_eval(c, n, &v) &&
        v.kind == cc::CcValueFloat && v.f > -9.3e18 && v.f < 1.8e19) {
        U128 q = 0;
        if (v.ld) {
            q = v.q;
        } else {
            q = common::softfloat_of_double(v.f);
        }
        int bits = static_cast<int>(cc::type_integer_bits(c, to));
        bool sg = cc::type_is_signed(c, to);
        I128 i = common::softfloat_to_integer_saturating(q, 128, true);

        /* in range only: out of range is undefined, and eval saturates as clang */
        if (i == common::softfloat_to_integer_saturating(q, bits, sg) ||
            cc::type_kind(c, to) == cc::AstTypeBool)
            return cc::node_integer_new(c, cc::constant_truncate(c, i, to), to,
                                        cc::node_at(c, n)->loc);
    }
    return UINT32_MAX;
}

uint32_t cast_insert(cc::Context *c, uint32_t n, cc::AstQualifiedType to,
                     int kind)
{
    uint32_t r = 0;

    if ((kind == cc::AstCastFloatToInteger) &&
        (r = cc::conversion_float_to_integer_fold(c, n, to)) != UINT32_MAX)
        [[unlikely]]
        return r;
    r = cc::node_new(c, cc::AstNodeCast, to, cc::node_at(c, n)->loc);

    cc::node_at(c, r)->a = n;
    cc::node_at(c, r)->aux = static_cast<uint16_t>(kind);
    r = cc::bitint_node_fold(c, r);
    if (cc::node_at(c, r)->op == cc::AstNodeCast &&
        ((kind == cc::AstCastIntegerToFloat &&
          cc::type_is_bitint(c, cc::node_at(c, n)->ty)) ||
         (kind == cc::AstCastFloatToInteger && cc::type_is_bitint(c, to)))) {
        cc::Value v{};
        if (cc::constant_eval(c, r, &v) && v.kind == cc::CcValueFloat) {
            /* Keep the original cast for constant-expression grammar checks.
			 * The emitter uses its already rounded floating value. */
            cc::node_at(c, r)->c =
                v.ld ? cc::node_float128_new(c, v.q, to, cc::node_at(c, n)->loc)
                     : cc::node_float_new(c, v.f, to, cc::node_at(c, n)->loc);
        } else {
            if (cc::target_is_x86_64(c) || pp::target_is_arm64(c->o->target))
                return cc::bitint_float_cast_build(c, n, to);
        }
    }
    return r;
}

VNOINLINE uint32_t conversion_decay_slow(cc::Context *c, uint32_t n,
                                         cc::AstQualifiedType t, int k)
{
    if (cc::type_at(c, t)->flags & cc::AstTypeFlagAtomic) {
        if ((cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue) &&
            cc::atomic_wide_type_is_wide(c, t))
            return cc::atomic_wide_load_build(c, n);
        return cc::cast_insert(
            c, n, cc::ast_type_unqualified(cc::type_unatomic(c, t)),
            cc::AstCastNop);
    }
    if (k == cc::AstTypeArray)
        return cc::cast_insert(c, n,
                               cc::type_pointer(c, cc::type_at(c, t)->base),
                               cc::AstCastArrayDecay);
    return cc::cast_insert(c, n,
                           cc::type_pointer(c, cc::ast_type_unqualified(t)),
                           cc::AstCastFunctionDecay);
}

const cc::Field *node_bitfield(cc::Context *c, uint32_t n)
{
    const cc::Node *x = cc::node_at(c, n);

    if (x->op == cc::AstNodeMember && (x->flags & cc::AstNodeFlagBitfield))
        return cc::node_member_field(c, x);
    return nullptr;
}

/* Some non-lvalue expressions retain bit-field width for integer
 * promotion. This is separate from cc_node_bitfield: sizeof/typeof may inspect
 * assignment, comma and prefix-increment results. Postfix results instead
 * have the ordinary declared type, as do explicit casts. */
static const cc::Field *conversion_promotion_bitfield(cc::Context *c,
                                                      uint32_t n)
{
    for (;;) {
        const cc::Node *x = cc::node_at(c, n);
        if (x->op == cc::AstNodeComma)
            n = x->b;
        else if (x->op == cc::AstNodeAssign ||
                 x->op == cc::AstNodePreIncrement ||
                 x->op == cc::AstNodePreDecrement)
            n = x->a;
        else
            return cc::node_bitfield(c, n);
    }
}

/* the type of n as an rvalue after integer promotion (bit-fields included) */
cc::AstQualifiedType node_promoted_type(cc::Context *c, uint32_t n)
{
    cc::AstQualifiedType t = cc::ast_type_unqualified(cc::node_at(c, n)->ty);
    const cc::Field *f = cc::conversion_promotion_bitfield(c, n);

    if (f && cc::type_is_integer(c, t) &&
        cc::type_kind(c, t) != cc::AstTypeBool && !cc::type_at(c, t)->n) {
        if (f->width < 32)
            return cc::type_basic(cc::AstTypeInt);
        if (f->width == 32 && cc::type_rank(c, t) <= 4) {
            if (cc::type_is_signed(c, t)) {
                return cc::type_basic(cc::AstTypeInt);
            }
            return cc::type_basic(cc::AstTypeUnsignedInt);
        }
        return cc::ast_qualified_type(cc::type_at(c, t)->canon, 0);
    }
    if (cc::type_is_integer(c, t))
        return cc::type_promote(c, t);
    return t;
}

/* whether a vector becomes another type of the same size
   (-flax-vector-conversions=) */
static bool vector_bits_convert(cc::Context *c, cc::AstQualifiedType from,
                                cc::AstQualifiedType to)
{
    const cc::AstQualifiedType x = cc::type_at(c, from)->base;
    const cc::AstQualifiedType y = cc::type_at(c, to)->base;
    if (cc::type_is_compatible(c, x, y))
        return true;
    switch (c->o->vector_conversions) {
    case frontend::VectorConversions::All:
        return true;
    case frontend::VectorConversions::Integer:
        return cc::type_kind_is_integer(cc::type_kind(c, x)) &&
               cc::type_kind_is_integer(cc::type_kind(c, y));
    case frontend::VectorConversions::None:
        return false;
    }
    return false;
}

int conversion_cast_kind(cc::Context *c, cc::AstQualifiedType from,
                         cc::AstQualifiedType to, uint32_t n)
{
    int fk = cc::type_kind(c, from), tk = cc::type_kind(c, to);

    if (tk == cc::AstTypeVoid)
        return cc::AstCastVoid;
    if (tk == cc::AstTypeBool) {
        if (fk == cc::AstTypeBool) {
            return cc::AstCastNop;
        }
        return cc::AstCastBool;
    }
    if (cc::type_kind_is_integer(tk) || tk == cc::AstTypeEnum) {
        if (cc::type_kind_is_integer(fk) || fk == cc::AstTypeEnum) {
            if (cc::type_size(c, from) == cc::type_size(c, to)) {
                return cc::AstCastNop;
            }
            return cc::AstCastInteger;
        }
        if (cc::type_kind_is_float(fk))
            return cc::AstCastFloatToInteger;
        if (fk == cc::AstTypePointer)
            return cc::AstCastPointerToInteger;
        return -1;
    }
    if (cc::type_kind_is_float(tk)) {
        if (cc::type_kind_is_integer(fk) || fk == cc::AstTypeEnum)
            return cc::AstCastIntegerToFloat;
        if (cc::type_kind_is_float(fk))
            return cc::AstCastFloatToFloat;
        return -1;
    }
    if (tk == cc::AstTypePointer) {
        if (fk == cc::AstTypePointer)
            return cc::AstCastPointerToPointer;
        if (cc::type_kind_is_integer(fk) || fk == cc::AstTypeEnum) {
            if (n && cc::expression_is_null_pointer_constant(c, n)) {
                return cc::AstCastNullPointer;
            }
            return cc::AstCastIntegerToPointer;
        }
        return -1;
    }
    if ((tk == cc::AstTypeStruct || tk == cc::AstTypeUnion) &&
        cc::type_is_compatible(c, cc::type_unatomic(c, from),
                               cc::type_unatomic(c, to)))
        return cc::AstCastNop;
    /* vectors of one size convert lane-agnostically (clang's lax integer vector conversions) */
    if (tk == cc::AstTypeVector && fk == cc::AstTypeVector &&
        cc::type_at(c, to)->size == cc::type_at(c, from)->size) {
        if ((cc::type_is_bool_vector(c, to) ||
             cc::type_is_bool_vector(c, from)) &&
            !cc::type_is_compatible(c, to, from))
            return -1;
        if (!vector_bits_convert(c, from, to))
            return -1;
        return cc::AstCastNop;
    }
    return -1;
}

/* is union type u a valid target for n (transparent unions, GNU casts to union) */
bool conversion_is_union_target(cc::Context *c, cc::AstQualifiedType u,
                                uint32_t n)
{
    const cc::Tag *r = &c->types.tags[cc::type_at(c, u)->aux];
    cc::AstQualifiedType from = cc::node_at(c, n)->ty;

    for (const auto &entry : r->fields_range()) {
        cc::AstQualifiedType ft = entry.ty;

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
bool expression_has_side_effects(cc::Context *c, uint32_t n)
{
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeCall:
    case cc::AstNodeAssign:
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
    case cc::AstNodeStatementExpression:
    case cc::AstNodeVaArg:
        return true;
    case cc::AstNodeBuiltin:
        if (!cc::builtin_is_pure(x->aux))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::expression_has_side_effects(c, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
    case cc::AstNodeAddress:
    case cc::AstNodeDereference:
    case cc::AstNodeMember:
    case cc::AstNodeSizeofVla:
        return cc::expression_has_side_effects(c, x->a);
    case cc::AstNodeIndex:
    case cc::AstNodeBinary:
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeComma:
    case cc::AstNodeComplex:
        return cc::expression_has_side_effects(c, x->a) ||
               cc::expression_has_side_effects(c, x->b);
    case cc::AstNodeConditional:
        return cc::expression_has_side_effects(c, x->a) ||
               cc::expression_has_side_effects(c, x->b) ||
               cc::expression_has_side_effects(c, x->c);
    default:
        return false;
    }
}

/* convert for an initialization, argument, return or assignment at loc */
uint32_t conversion_apply_as(cc::Context *c, uint32_t n,
                             cc::AstQualifiedType to, int what, uint32_t loc)
{
    uint8_t sw = c->cv_what;
    uint32_t sl = c->cv_loc;

    c->cv_what = static_cast<uint8_t>(what), c->cv_loc = loc;
    if ((c->constexpr_init && what == cc::CcConversionContextInitializer) &&
        !cc::node_is_error(c, n)) [[unlikely]]
        cc::constexpr_conversion_check(c, n, to);
    if (what) {
        n = cc::conversion_check(c, n, to);
        if (!(cc::node_at(c, n)->flags & cc::AstNodeFlagError))
            cc::conversion_constant_check(c, n, to);
    }
    n = cc::conversion_apply(c, n, to);
    c->cv_what = sw, c->cv_loc = sl;
    return n;
}

VNOINLINE uint32_t conversion_apply_slow(cc::Context *c, uint32_t n,
                                         cc::AstQualifiedType to)
{
    cc::AstQualifiedType from = cc::node_at(c, n)->ty;
    int k = 0;

    if (cc::type_is_complex(c, to) &&
        (cc::type_is_arithmetic(c, from) || cc::type_is_complex(c, from)))
        return cc::complex_convert(c, n, to);
    if (cc::type_is_complex(c, from) && cc::type_kind(c, to) == cc::AstTypeBool)
        return cc::complex_to_bool(c, n);
    if (cc::type_is_complex(c, from) &&
        cc::type_is_arithmetic(c, to)) /* the real part */
        return cc::conversion_apply(
            c, cc::node_rvalue(c, cc::complex_part(c, n, 0)), to);
    k = cc::conversion_cast_kind(c, from, to, n);
    if (k < 0 && cc::type_is_vector(c, to) && cc::type_at(c, to)->ext &&
        cc::type_is_arithmetic(c, from) && !cc::type_is_complex(c, from))
        /* clang: a scalar converts to an ext_vector_type by splatting */
        return cc::cast_insert(
            c, cc::conversion_apply(c, n, cc::type_at(c, to)->base),
            cc::ast_type_unqualified(to), cc::AstCastSplat);
    if (k < 0) {
        if (cc::type_kind(c, to) == cc::AstTypeUnion &&
            cc::conversion_is_union_target(c, to, n))
            return cc::cast_insert(c, n, to, cc::AstCastUnion);
        cc::conversion_invalid_report(c, n, to);
        return n;
    }
    return cc::cast_insert(c, n, to, k);
}

static VNOINLINE uint32_t node_rvalue_promote(cc::Context *c, uint32_t n)
{
    {
        cc::AstQualifiedType p = cc::node_promoted_type(c, n);

        if (p != cc::ast_type_unqualified(cc::node_at(c, n)->ty) ||
            cc::node_bitfield(c, n))
            return cc::cast_insert(
                c, n, p,
                cc::type_size(c, p) ==
                            cc::type_size(c, cc::node_at(c, n)->ty) &&
                        !cc::node_bitfield(c, n)
                    ? cc::AstCastNop
                    : cc::AstCastInteger);
    }
    return n;
}

/* value of n as an rvalue of its promoted type */
uint32_t node_rvalue(cc::Context *c, uint32_t n)
{
    const cc::Node *x = nullptr;
    const cc::Ctype *t = nullptr;

    n = cc::conversion_decay(c, n);
    x = cc::node_at(c, n), t = cc::type_at(c, x->ty);
    /* int and wider, not a bit-field: already promoted */
    if (t->kind >= cc::AstTypeInt && t->kind <= cc::AstTypeUint128 &&
        t->canon == cc::ast_type_index(x->ty) &&
        !cc::conversion_promotion_bitfield(c, n))
        return n;
    if (!cc::type_kind_is_integer(t->kind) && t->kind != cc::AstTypeEnum)
        return n;
    return cc::node_rvalue_promote(c, n);
}

void node_require_scalar(cc::Context *c, uint32_t n, const char *what)
{
    if (!cc::type_is_scalar(c, cc::node_at(c, n)->ty))
        cc::report_error(c, cc::node_at(c, n)->loc,
                         "%s requires a scalar operand", what);
}

/* n is assigned (or incremented) by the operator at loc */
bool node_require_lvalue(cc::Context *c, uint32_t n, uint32_t loc)
{
    diag::Span
        r{}; /* the operand's range, for the diagnostics only (pp_token_end_find is not free) */

    if (!(cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue)) {
        r = cc::node_range(c, n);
        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "expression is not assignable");
        return false;
    }
    if (cc::ast_type_qualifiers(cc::node_at(c, n)->ty) &
        cc::AstQualifierConst) {
        r = cc::node_range(c, n);
        if (cc::node_at(c, n)->op == cc::AstNodeVariable) {
            const cc::Sym *v = &c->syms[cc::node_at(c, n)->a];
            diag::Span vr = {.b = v->plb,
                             .e = pp::token_end_find(c->p, v->ple)};

            if (!v->ple)
                vr = VCC_LITERAL(diag::Span, v->loc, v->loc);
            cc::report(
                c, "error", loc, &r, 1, nullptr, 0,
                "cannot assign to variable '%.*s' with const-qualified type "
                "'%s'",
                cc::identifier_length(v->name), cc::identifier_string(v->name),
                cc::tyname(c, cc::node_at(c, n)->ty));
            cc::report(c, "note", v->loc, &vr, 1, nullptr, 0,
                       "variable '%.*s' declared const here",
                       cc::identifier_length(v->name),
                       cc::identifier_string(v->name));
        } else {
            cc::report(c, "error", loc, &r, 1, nullptr, 0,
                       "read-only variable is not assignable");
        }
        return false;
    }
    return true;
}

} // namespace cc

} // extern "C++"
