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
static VNOINLINE uint32_t conversion_float_to_integer_fold(Context *c,
                                                           uint32_t n,
                                                           AstQualifiedType to)
{
    Value v{};

    if (!type_is_bitint(c, to) && constant_eval(c, n, &v) &&
        v.kind == ValueKind::Float && v.f > -9.3e18 && v.f < 1.8e19) {
        U128 q = v.ld ? v.q : common::softfloat_of_double(v.f);
        int bits = static_cast<int>(type_integer_bits(c, to));
        bool sg = type_is_signed(c, to);
        I128 i = common::softfloat_to_integer_saturating(q, 128, true);

        /* in range only: out of range is undefined, and eval saturates as clang */
        if (i == common::softfloat_to_integer_saturating(q, bits, sg) ||
            type_kind(c, to) == AstTypeKind::Bool)
            return node_integer_new(c, constant_truncate(c, i, to), to,
                                    node_at(c, n)->loc);
    }
    return UINT32_MAX;
}

uint32_t cast_insert(Context *c, uint32_t n, AstQualifiedType to,
                     AstCastKind kind)
{
    uint32_t r = 0;

    if ((kind == AstCastKind::FloatToInteger) &&
        (r = conversion_float_to_integer_fold(c, n, to)) != UINT32_MAX)
        [[unlikely]]
        return r;
    r = node_new(c, AstNodeKind::Cast, to, node_at(c, n)->loc);

    node_at(c, r)->a = n;
    node_at(c, r)->aux = static_cast<uint16_t>(kind);
    r = bitint_node_fold(c, r);
    if (node_at(c, r)->op == AstNodeKind::Cast &&
        ((kind == AstCastKind::IntegerToFloat &&
          type_is_bitint(c, node_at(c, n)->ty)) ||
         (kind == AstCastKind::FloatToInteger && type_is_bitint(c, to)))) {
        Value v{};
        if (constant_eval(c, r, &v) && v.kind == ValueKind::Float) {
            /* Keep the original cast for constant-expression grammar checks.
			 * The emitter uses its already rounded floating value. */
            node_at(c, r)->c =
                v.ld ? node_float128_new(c, v.q, to, node_at(c, n)->loc)
                     : node_float_new(c, v.f, to, node_at(c, n)->loc);
        } else {
            if (target_is_x86_64(c) || pp::target_is_arm64(c->o->target))
                return bitint_float_cast_build(c, n, to);
        }
    }
    return r;
}

VNOINLINE uint32_t conversion_decay_slow(Context *c, uint32_t n,
                                         AstQualifiedType t, AstTypeKind k)
{
    if (type_at(c, t)->flags & AstTypeFlagAtomic) {
        if ((node_at(c, n)->flags & AstNodeFlagLvalue) &&
            atomic_wide_type_is_wide(c, t))
            return atomic_wide_load_build(c, n);
        return cast_insert(c, n, ast_type_unqualified(type_unatomic(c, t)),
                           AstCastKind::Nop);
    }
    if (k == AstTypeKind::Array)
        return cast_insert(c, n, type_pointer(c, type_at(c, t)->base),
                           AstCastKind::ArrayDecay);
    return cast_insert(c, n, type_pointer(c, ast_type_unqualified(t)),
                       AstCastKind::FunctionDecay);
}

const Field *node_bitfield(Context *c, uint32_t n)
{
    const Node *x = node_at(c, n);

    if (x->op == AstNodeKind::Member && (x->flags & AstNodeFlagBitfield))
        return node_member_field(c, x);
    return {};
}

/* Some non-lvalue expressions retain bit-field width for integer
 * promotion. This is separate from cc_node_bitfield: sizeof/typeof may inspect
 * assignment, comma and prefix-increment results. Postfix results instead
 * have the ordinary declared type, as do explicit casts. */
static const Field *conversion_promotion_bitfield(Context *c, uint32_t n)
{
    for (;;) {
        const Node *x = node_at(c, n);
        if (x->op == AstNodeKind::Comma)
            n = x->b;
        else if (x->op == AstNodeKind::Assign ||
                 x->op == AstNodeKind::PreIncrement ||
                 x->op == AstNodeKind::PreDecrement)
            n = x->a;
        else
            return node_bitfield(c, n);
    }
}

/* the type of n as an rvalue after integer promotion (bit-fields included) */
AstQualifiedType node_promoted_type(Context *c, uint32_t n)
{
    AstQualifiedType t = ast_type_unqualified(node_at(c, n)->ty);
    const Field *f = conversion_promotion_bitfield(c, n);

    if (f && type_is_integer(c, t) && type_kind(c, t) != AstTypeKind::Bool &&
        !type_at(c, t)->n) {
        if (f->width < 32)
            return type_basic(AstTypeKind::Int);
        if (f->width == 32 && type_rank(c, t) <= 4) {
            if (type_is_signed(c, t)) {
                return type_basic(AstTypeKind::Int);
            }
            return type_basic(AstTypeKind::UnsignedInt);
        }
        return ast_qualified_type(type_at(c, t)->canon, 0);
    }
    if (type_is_integer(c, t))
        return type_promote(c, t);
    return t;
}

/* whether a vector becomes another type of the same size
   (-flax-vector-conversions=) */
static bool vector_bits_convert(Context *c, AstQualifiedType from,
                                AstQualifiedType to)
{
    const AstQualifiedType x = type_at(c, from)->base;
    const AstQualifiedType y = type_at(c, to)->base;
    if (type_is_compatible(c, x, y))
        return true;
    switch (c->o->vector_conversions) {
    case frontend::VectorConversions::All:
        return true;
    case frontend::VectorConversions::Integer:
        return type_kind_is_integer(type_kind(c, x)) &&
               type_kind_is_integer(type_kind(c, y));
    case frontend::VectorConversions::None:
        return false;
    }
    return false;
}

AstCastKind conversion_cast_kind(Context *c, AstQualifiedType from,
                                 AstQualifiedType to, uint32_t n)
{
    AstTypeKind fk = type_kind(c, from), tk = type_kind(c, to);

    if (tk == AstTypeKind::Void)
        return AstCastKind::Void;
    if (tk == AstTypeKind::Bool) {
        if (fk == AstTypeKind::Bool) {
            return AstCastKind::Nop;
        }
        return AstCastKind::Bool;
    }
    if (type_kind_is_integer(tk) || tk == AstTypeKind::Enum) {
        if (type_kind_is_integer(fk) || fk == AstTypeKind::Enum) {
            if (type_size(c, from) == type_size(c, to)) {
                return AstCastKind::Nop;
            }
            return AstCastKind::Integer;
        }
        if (type_kind_is_float(fk))
            return AstCastKind::FloatToInteger;
        if (fk == AstTypeKind::Pointer)
            return AstCastKind::PointerToInteger;
        return AstCastKind::None;
    }
    if (type_kind_is_float(tk)) {
        if (type_kind_is_integer(fk) || fk == AstTypeKind::Enum)
            return AstCastKind::IntegerToFloat;
        if (type_kind_is_float(fk))
            return AstCastKind::FloatToFloat;
        return AstCastKind::None;
    }
    if (tk == AstTypeKind::Pointer) {
        if (fk == AstTypeKind::Pointer)
            return AstCastKind::PointerToPointer;
        if (type_kind_is_integer(fk) || fk == AstTypeKind::Enum) {
            if (n && expression_is_null_pointer_constant(c, n)) {
                return AstCastKind::NullPointer;
            }
            return AstCastKind::IntegerToPointer;
        }
        return AstCastKind::None;
    }
    if ((tk == AstTypeKind::Struct || tk == AstTypeKind::Union) &&
        type_is_compatible(c, type_unatomic(c, from), type_unatomic(c, to)))
        return AstCastKind::Nop;
    /* vectors of one size convert lane-agnostically (clang's lax integer vector conversions) */
    if (tk == AstTypeKind::Vector && fk == AstTypeKind::Vector &&
        type_at(c, to)->size == type_at(c, from)->size) {
        if ((type_is_bool_vector(c, to) || type_is_bool_vector(c, from)) &&
            !type_is_compatible(c, to, from))
            return AstCastKind::None;
        if (!vector_bits_convert(c, from, to))
            return AstCastKind::None;
        return AstCastKind::Nop;
    }
    return AstCastKind::None;
}

/* is union type u a valid target for n (transparent unions, GNU casts to union) */
bool conversion_is_union_target(Context *c, AstQualifiedType u, uint32_t n)
{
    const Tag *r = &c->types.tags[type_at(c, u)->aux];
    AstQualifiedType from = node_at(c, n)->ty;

    for (const auto &entry : r->fields_range()) {
        AstQualifiedType ft = entry.ty;

        if (type_is_compatible(c, ft, from))
            return true;
        if (type_is_pointer(c, ft) &&
            (type_is_pointer(c, from) ||
             expression_is_null_pointer_constant(c, n)))
            return true;
    }
    return false;
}

/* an expression that changes something (for sizes evaluated only for their effects) */
bool expression_has_side_effects(Context *c, uint32_t n)
{

    if (!n)
        return false;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Call:
    case AstNodeKind::Assign:
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
    case AstNodeKind::StatementExpression:
    case AstNodeKind::VaArg:
        return true;
    case AstNodeKind::Builtin:
        if (!builtin_is_pure(x->builtin_id()))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (expression_has_side_effects(c, c->lists[x->b + i]))
                return true;
        return false;
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
    case AstNodeKind::Address:
    case AstNodeKind::Dereference:
    case AstNodeKind::Member:
    case AstNodeKind::SizeofVla:
        return expression_has_side_effects(c, x->a);
    case AstNodeKind::Index:
    case AstNodeKind::Binary:
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
    case AstNodeKind::Comma:
    case AstNodeKind::Complex:
        return expression_has_side_effects(c, x->a) ||
               expression_has_side_effects(c, x->b);
    case AstNodeKind::Conditional:
        return expression_has_side_effects(c, x->a) ||
               expression_has_side_effects(c, x->b) ||
               expression_has_side_effects(c, x->c);
    default:
        return false;
    }
}

/* convert for an initialization, argument, return or assignment at loc */
uint32_t conversion_apply_as(Context *c, uint32_t n, AstQualifiedType to,
                             ConversionContext what, uint32_t loc)
{
    ConversionContext sw = c->cv_what;
    uint32_t sl = c->cv_loc;

    c->cv_what = what, c->cv_loc = loc;
    if ((c->constexpr_init && what == ConversionContext::Initializer) &&
        !node_is_error(c, n)) [[unlikely]]
        constexpr_conversion_check(c, n, to);
    if (what != ConversionContext::None) {
        n = conversion_check(c, n, to);
        if (!(node_at(c, n)->flags & AstNodeFlagError))
            conversion_constant_check(c, n, to);
    }
    n = conversion_apply(c, n, to);
    c->cv_what = sw, c->cv_loc = sl;
    return n;
}

VNOINLINE uint32_t conversion_apply_slow(Context *c, uint32_t n,
                                         AstQualifiedType to)
{
    AstQualifiedType from = node_at(c, n)->ty;

    if (type_is_complex(c, to) &&
        (type_is_arithmetic(c, from) || type_is_complex(c, from)))
        return complex_convert(c, n, to);
    if (type_is_complex(c, from) && type_kind(c, to) == AstTypeKind::Bool)
        return complex_to_bool(c, n);
    if (type_is_complex(c, from) &&
        type_is_arithmetic(c, to)) /* the real part */
        return conversion_apply(c, node_rvalue(c, complex_part(c, n, 0)), to);
    AstCastKind k = conversion_cast_kind(c, from, to, n);
    if (k == AstCastKind::None && type_is_vector(c, to) &&
        type_at(c, to)->ext && type_is_arithmetic(c, from) &&
        !type_is_complex(c, from))
        /* clang: a scalar converts to an ext_vector_type by splatting */
        return cast_insert(c, conversion_apply(c, n, type_at(c, to)->base),
                           ast_type_unqualified(to), AstCastKind::Splat);
    if (k == AstCastKind::None) {
        if (type_kind(c, to) == AstTypeKind::Union &&
            conversion_is_union_target(c, to, n))
            return cast_insert(c, n, to, AstCastKind::Union);
        conversion_invalid_report(c, n, to);
        return n;
    }
    return cast_insert(c, n, to, k);
}

static VNOINLINE uint32_t node_rvalue_promote(Context *c, uint32_t n)
{
    {
        AstQualifiedType p = node_promoted_type(c, n);

        if (p != ast_type_unqualified(node_at(c, n)->ty) || node_bitfield(c, n))
            return cast_insert(c, n, p,
                               type_size(c, p) ==
                                           type_size(c, node_at(c, n)->ty) &&
                                       !node_bitfield(c, n)
                                   ? AstCastKind::Nop
                                   : AstCastKind::Integer);
    }
    return n;
}

/* value of n as an rvalue of its promoted type */
uint32_t node_rvalue(Context *c, uint32_t n)
{

    n = conversion_decay(c, n);
    const Node *x = node_at(c, n);
    const Ctype *t = type_at(c, x->ty);
    /* int and wider, not a bit-field: already promoted */
    if (t->kind >= AstTypeKind::Int && t->kind <= AstTypeKind::Uint128 &&
        t->canon == ast_type_index(x->ty) &&
        !conversion_promotion_bitfield(c, n))
        return n;
    if (!type_kind_is_integer(t->kind) && t->kind != AstTypeKind::Enum)
        return n;
    return node_rvalue_promote(c, n);
}

void node_require_scalar(Context *c, uint32_t n, const char *what)
{
    if (!type_is_scalar(c, node_at(c, n)->ty))
        report_error(c, node_at(c, n)->loc, "%s requires a scalar operand",
                     what);
}

/* n is assigned (or incremented) by the operator at loc */
bool node_require_lvalue(Context *c, uint32_t n, uint32_t loc)
{
    diag::Span
        r{}; /* the operand's range, for the diagnostics only (pp_token_end_find is not free) */

    if (!(node_at(c, n)->flags & AstNodeFlagLvalue)) {
        r = node_range(c, n);
        report(c, "error", loc, common::vspan(&r, 1), {},
               "expression is not assignable");
        return false;
    }
    if (ast_type_qualifiers(node_at(c, n)->ty) & AstQualifierConst) {
        r = node_range(c, n);
        if (node_at(c, n)->op == AstNodeKind::Variable) {
            const Sym *v = &c->syms[node_at(c, n)->a];
            diag::Span vr = {.b = v->plb,
                             .e = pp::token_end_find(c->p, v->ple)};

            if (!v->ple)
                vr = VCC_LITERAL(diag::Span, v->loc, v->loc);
            report(c, "error", loc, common::vspan(&r, 1), {},
                   "cannot assign to variable '%.*s' with const-qualified type "
                   "'%s'",
                   identifier_length(v->name), identifier_string(v->name),
                   tyname(c, node_at(c, n)->ty));
            report(c, "note", v->loc, common::vspan(&vr, 1), {},
                   "variable '%.*s' declared const here",
                   identifier_length(v->name), identifier_string(v->name));
        } else {
            report(c, "error", loc, common::vspan(&r, 1), {},
                   "read-only variable is not assignable");
        }
        return false;
    }
    return true;
}

} // namespace cc

} // extern "C++"
