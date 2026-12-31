/* vcc front end: constant evaluation (integer constant expressions and foldable ones, as clang) */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"
#include "common/softfloat.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* an integer of type T holds a relocated address (clang: a wider one of a
   32-bit target is no constant) */
static bool holds_address(Context *c, AstQualifiedType t)
{
    const uint64_t size = type_size(c, t);

    if (target_is_ilp32(c))
        return size == pointer_size(c);
    return size >= pointer_size(c);
}

static common::IntegerType constant_integer_type(Context *c, AstQualifiedType t)
{
    return {.bits = type_integer_bits(c, t), .is_signed = type_is_signed(c, t)};
}

I128 constant_truncate(Context *c, I128 v, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);

    if (k == AstTypeKind::Bool)
        return v != 0;
    if (k == AstTypeKind::Pointer && type_size(c, t) == 4)
        return static_cast<I128>(static_cast<uint32_t>(v));
    if (k == AstTypeKind::Pointer)
        return static_cast<I128>(static_cast<uint64_t>(v));
    return common::integer_extend(constant_integer_type(c, t),
                                  static_cast<U128>(v));
}

/* the size pointer arithmetic on `ptr` steps by: 1 for void and function pointers (GNU) */
uint64_t pointer_element_size(Context *c, AstQualifiedType ptr)
{
    AstQualifiedType b = type_at(c, ptr)->base;
    AstTypeKind k = type_kind(c, b);

    if (k == AstTypeKind::Void || k == AstTypeKind::Function)
        return 1;
    return type_size(c, b);
}

static bool constant_eval_address(Context *c, uint32_t n, Value *v);

const Field *node_member_field(Context *c, const Node *x)
{
    return &c->types.tags[x->b].f[x->c];
}

static bool constant_eval_address(Context *c, uint32_t n, Value *v)
{
    const Node *x = node_at(c, n);

    memset(v, 0, sizeof(*v));
    switch (x->op) {
    case AstNodeKind::Variable: {
        const Sym *s = &c->syms[x->a];

        if (s->kind == AstSymbolKind::Function ||
            (s->kind == AstSymbolKind::Variable &&
             (s->flags & AstSymbolFlagGlobal ||
              s->sc == AstStorageClass::Static))) {
            v->kind = ValueKind::Address;
            v->sym = x->a;
            return true;
        }
        return false;
    }
    case AstNodeKind::String:
        v->kind = ValueKind::Address;
        v->str = x->a + 1;
        return true;
    case AstNodeKind::CompoundLiteral:
        if (c->syms[x->b].flags & AstSymbolFlagGlobal ||
            c->syms[x->b].sc == AstStorageClass::Static) {
            v->kind = ValueKind::Address;
            v->sym = x->b;
            return true;
        }
        return false;
    case AstNodeKind::Member: {
        const Field *f = node_member_field(c, x);

        if (f->bitfield || !constant_eval_address(c, x->a, v))
            return false;
        v->i += static_cast<I128>(f->off / 8);
        v->ice = false;
        return true;
    }
    case AstNodeKind::Index: {
        Value b{};

        if (!constant_eval(c, x->a, v) || !constant_eval(c, x->b, &b) ||
            b.kind != ValueKind::Integer)
            return false;
        if (v->kind != ValueKind::Address && v->kind != ValueKind::Integer)
            return false;
        v->i += b.i * static_cast<I128>(
                          pointer_element_size(c, node_at(c, x->a)->ty));
        v->ice = false;
        return true;
    }
    case AstNodeKind::Dereference:
        if (!constant_eval(c, x->a, v))
            return false;
        v->ice = false;
        return v->kind == ValueKind::Address || v->kind == ValueKind::Integer;
    default:
        return false;
    }
}

static bool constant_is_float_literal(Context *c, uint32_t n)
{
    while (node_at(c, n)->op == AstNodeKind::Cast &&
           node_at(c, n)->cast_kind() == AstCastKind::Nop)
        n = node_at(c, n)->a;
    return node_at(c, n)->op == AstNodeKind::FloatNumber;
}

/* binary128 folding: a value is exact at that precision (ld) or a double or an integer */
static void constant_float128_set(Value *v, U128 q)
{
    v->kind = ValueKind::Float;
    v->ld = true;
    v->q = q;
    v->f = common::softfloat_to_double(q);
}
U128 constant_float128_get(const Value *v, bool sgn)
{
    if (v->kind == ValueKind::Integer) {
        return common::softfloat_of_integer(v->i, sgn);
    }
    if (v->ld) {
        return v->q;
    }
    return common::softfloat_of_double(v->f);
}
/* nonzero, as a condition */
static bool value_is_nonzero(Context *c, const Value *v)
{
    if (v->kind == ValueKind::Bitint) {
        return bitint_value_is_nonzero(c, v);
    }
    if (v->ld) {
        return common::softfloat_is_nonzero(v->q);
    }
    return v->f != 0;
}

common::FloatFormat constant_float_format(Context *c, AstQualifiedType t)
{
    if (type_is_float128(c, t)) {
        if (float_precision_bits(c, t) == VSOFTFLOAT_X87_80)
            return common::FloatFormat::X87Extended;
        return common::FloatFormat::Binary128;
    }
    switch (type_kind(c, t)) {
    case AstTypeKind::Float16:
        return common::FloatFormat::Binary16;
    case AstTypeKind::Bfloat16:
        return common::FloatFormat::BFloat16;
    case AstTypeKind::Float:
        return common::FloatFormat::Binary32;
    default:
        return common::FloatFormat::Binary64;
    }
}

/* v = q, which is rounded to the type t */
static void constant_float_set(Context *c, Value *v, U128 q, AstQualifiedType t)
{
    *v = {};
    constant_float128_set(v, q);
    if (!type_is_float128(c, t))
        v->ld = false, v->q = 0;
}

/* v, a number of type `from`, converted to the type `to`: rounded once, and a
   NaN quieted ([C23 6.3.1.4], [6.3.1.5]).  False: `to` is no such type. */
bool constant_number_convert(Context *c, Value *v, AstQualifiedType from,
                             AstQualifiedType to)
{
    if (ast_type_unqualified(from) == ast_type_unqualified(to))
        return true;
    const bool is_signed = type_is_signed(c, from);
    if (type_is_integer(c, to)) {
        I128 i = v->i;
        if (v->kind == ValueKind::Float) {
            const U128 q = constant_float128_get(v, true);
            if (type_kind(c, to) == AstTypeKind::Bool)
                i = static_cast<I128>(common::softfloat_is_nonzero(q));
            else
                i = common::softfloat_to_integer_saturating(
                    q, static_cast<int>(type_integer_bits(c, to)),
                    type_is_signed(c, to));
        }
        *v = {.kind = ValueKind::Integer, .i = constant_truncate(c, i, to)};
        return true;
    }
    if (!type_is_float(c, to))
        return false;
    const common::FloatFormat format = constant_float_format(c, to);
    U128 q = 0;
    if (v->kind == ValueKind::Integer) {
        q = common::float_of_integer(format, v->i, is_signed);
    } else {
        q = common::float_round(format, constant_float128_get(v, true));
        if (common::softfloat_is_nan(q))
            q |= static_cast<U128>(1) << 111;
    }
    constant_float_set(c, v, q, to);
    return true;
}

/* x = a op b, one operand floating */
static bool constant_float_binary(Context *c, const Node *x, const Value *a,
                                  const Value *b, Value *v)
{
    AstQualifiedType lt = node_at(c, x->a)->ty, rt = node_at(c, x->b)->ty;
    bool wide = a->ld || b->ld || type_is_float128(c, x->ty) ||
                type_is_float128(c, lt) || type_is_float128(c, rt);
    common::FloatFormat format = constant_float_format(c, x->ty);
    U128 l = 0, r = 0;

    if (wide) {
        int p = float_precision_bits(c, lt);
        common::keep_min(p, float_precision_bits(c, rt));
        format = common::FloatFormat::Binary128;
        if (p == VSOFTFLOAT_X87_80)
            format = common::FloatFormat::X87Extended;
        l = common::softfloat_to_precision(
            constant_float128_get(a, type_is_signed(c, lt)), p);
        r = common::softfloat_to_precision(
            constant_float128_get(b, type_is_signed(c, rt)), p);
    } else {
        auto operand = [](const Value *o) {
            if (o->kind == ValueKind::Float)
                return common::softfloat_of_double(o->f);
            return common::softfloat_of_double(static_cast<double>(o->i));
        };
        l = operand(a);
        r = operand(b);
    }
    v->kind = ValueKind::Integer;
    v->ld = false;
    common::Comparison comparison{};
    if (comparison_of(x->aux, &comparison)) {
        v->i = common::float_compare(comparison, l, r);
        return true;
    }
    common::FloatOperation operation{};
    if (!float_operation_of(x->aux, &operation))
        return false;
    U128 q = common::float_operate(operation, format,
                                   common::FloatRounding::NearestEven, l, r)
                 .value;
    if (wide) {
        constant_float128_set(v, q);
    } else {
        v->kind = ValueKind::Float;
        v->f = common::softfloat_to_double(q);
    }
    return true;
}

/* x = l op r on integers: signed overflow wraps (-Winteger-overflow warns
   elsewhere), a division by zero is not constant */
static bool constant_integer_binary(Context *c, const Node *x, I128 l, I128 r,
                                    Value *v)
{
    /* the operands are converted to the common type, the left one's */
    AstQualifiedType ot = node_at(c, x->a)->ty;
    common::Comparison comparison{};
    common::IntegerOperation operation{};

    v->kind = ValueKind::Integer;
    if (comparison_of(x->aux, &comparison)) {
        common::IntegerType type = constant_integer_type(c, ot);
        v->i = constant_truncate(
            c,
            common::integer_compare(
                comparison, type.is_signed,
                common::integer_extend(type, static_cast<U128>(l)),
                common::integer_extend(type, static_cast<U128>(r))),
            x->ty);
        return true;
    }
    if (!integer_operation_of(x->aux, &operation))
        return false;
    common::IntegerType type = constant_integer_type(c, x->ty);
    if (operation == common::IntegerOperation::ShiftLeft ||
        operation == common::IntegerOperation::ShiftRight) {
        /* as clang's C folding (shift-count-overflow warns): a count over
           the width is width - 1, a negative count shifts the other way */
        if (r < 0) {
            if (operation == common::IntegerOperation::ShiftLeft) {
                operation = common::IntegerOperation::ShiftRight;
            } else {
                operation = common::IntegerOperation::ShiftLeft;
            }
            r = static_cast<I128>(-static_cast<U128>(r));
        }
        if (static_cast<U128>(r) >= type.bits)
            r = static_cast<I128>(type.bits - 1);
    }
    common::IntegerResult result =
        common::integer_operate(operation, type, l, r);
    /* the least value divided by -1 wraps; shift counts are clamped above */
    if (result.trapped && !r)
        return false;
    v->i = constant_truncate(c, result.value, x->ty);
    return true;
}

/* an address that may be null: a weak symbol's (clang: Decl::isWeak) */
static bool value_is_weak(const Context *c, const Value *v)
{
    return v->kind == ValueKind::Address && v->sym &&
           (c->syms[v->sym].flags & AstSymbolFlagWeak);
}

int count_leading_zeros_128(U128 x, unsigned bits)
{
    int n = 0;

    for (int b = static_cast<int>(bits) - 1; b >= 0 && !((x >> b) & 1); b--)
        n++;
    return n;
}

/* Initializers may refer back to themselves, directly or through another const.
   Emit workers evaluate the same immutable cc concurrently: keep each recursion
   path thread-local, and distinguish symbols from different translation units. */
struct ConstantEvalGuard {
    ConstantEvalGuard *prev;
    uint32_t sym;
    Context *owner;
};
static thread_local ConstantEvalGuard *constant_eval_path;

/* Aggregate copies keep a reference to the source object in the AST. Follow
   only certified constant objects, with the same cycle guard as evaluation. */
static bool constexpr_unwrap(Context *c, uint32_t n, uint32_t *out, bool *ice)
{
    const Node *x = node_at(c, n);

    if (port::stack_guard_low())
        return false;
    if (x->op == AstNodeKind::Cast && x->cast_kind() == AstCastKind::Nop)
        return constexpr_unwrap(c, x->a, out, ice);
    if (x->op == AstNodeKind::CompoundLiteral) {
        *ice = false;
        return constexpr_unwrap(c, x->a, out, ice);
    }
    if (x->op == AstNodeKind::Variable) {
        const Sym *s = &c->syms[x->a];

        if (!(s->flags & AstSymbolFlagConstexpr) || !s->body ||
            (s->flags & AstSymbolFlagInvalid))
            return false;
        for (ConstantEvalGuard *p = constant_eval_path; p; p = p->prev)
            if (p->owner == c && p->sym == x->a)
                return false;
        ConstantEvalGuard frame = {
            .prev = constant_eval_path, .sym = x->a, .owner = c};

        constant_eval_path = &frame;
        bool ok = constexpr_unwrap(c, s->body, out, ice);
        constant_eval_path = frame.prev;
        return ok;
    }
    *out = n;
    return true;
}

/* A zero initializer or a string element need not exist as an AST node.
   Keep those values here rather than appending nodes/pool entries while emit
   workers are traversing the already parsed translation unit. */
struct ConstexprObject {
    uint32_t init; /* 0: implicit zero or the integer value below */
    AstQualifiedType ty;
    I128 integer;
    const RawData *raw; /* the object's bytes (a const static, no tree) */
    uint64_t raw_at;    /* byte offset of this subobject in raw */
};

/* The scalar a raw subobject holds; false for what bytes cannot say
   (relocations, bit-fields, pointers, long double). */
static bool constexpr_raw_scalar(Context *c, const ConstexprObject &o, Value *v)
{
    uint64_t size = type_size(c, o.ty);

    if (!type_is_scalar(c, o.ty) || type_is_pointer(c, o.ty) || size == 0 ||
        size > 8 || o.raw_at + size > o.raw->size)
        return false;
    for (uint32_t i = 0; i < o.raw->relocation_count; i++)
        if (o.raw->relocations[i].offset < o.raw_at + size &&
            o.raw->relocations[i].offset + o.raw->relocations[i].size >
                o.raw_at)
            return false;
    uint64_t bits = 0;
    for (uint64_t i = 0; i < size; i++)
        bits |= static_cast<uint64_t>(o.raw->bytes[o.raw_at + i]) << (8 * i);
    memset(v, 0, sizeof *v);
    if (type_is_float(c, o.ty))
        return false;
    v->kind = ValueKind::Integer;
    v->i = constant_truncate(c, static_cast<I128>(bits), o.ty);
    return true;
}

static bool constexpr_object_unwrap(Context *c, ConstexprObject *obj, bool *ice)
{
    if (!obj->init)
        return true;
    if (obj->raw)
        return true;
    if (!constexpr_unwrap(c, obj->init, &obj->init, ice))
        return false;
    obj->ty = node_at(c, obj->init)->ty;
    return true;
}

/* Resolve a constant aggregate subobject to the initializer which supplies it.
   Identity matters: a const object is not a C23 constexpr object. */
static bool constexpr_subobject(Context *c, uint32_t n, ConstexprObject *out,
                                bool *ice, bool static_fold)
{
    const Node *x = node_at(c, n);
    ConstexprObject obj{};

    *out = VCC_LITERAL(ConstexprObject, .ty = x->ty);
    switch (x->op) {
    case AstNodeKind::Variable: {
        const Sym *s = &c->syms[x->a];

        if ((!s->body && !s->raw) || (s->flags & AstSymbolFlagInvalid) ||
            s->kind != AstSymbolKind::Variable)
            return false;
        if (!s->body && (!static_fold || (s->flags & AstSymbolFlagConstexpr)))
            return false;
        if (!(s->flags & AstSymbolFlagConstexpr)) {
            /* clang, static data only: a read of a const, non-volatile object with an
			   initializer (clk_main[0], ca[1].index), not an ICE (int e[ci[0]] is a
			   folded VLA), not for a constexpr definition (cc_constexpr_initializer_is_ok) */
            AstQualifiedType t = s->ty;
            int q = ast_type_qualifiers(t);

            while (type_is_array(c, t))
                t = type_at(c, t)->base, q |= ast_type_qualifiers(t);
            if (!static_fold ||
                (q & (AstQualifierConst | AstQualifierVolatile)) !=
                    AstQualifierConst)
                return false;
            *ice = false;
        }
        out->init = s->body;
        if (!s->body) {
            out->raw = s->raw;
            out->ty = s->ty;
        }
        return true;
    }
    case AstNodeKind::Complex:
        out->init = n;
        *ice = false;
        return true;
    case AstNodeKind::CompoundLiteral: {
        uint32_t bad = 0;

        /* Static folding must validate the complete literal, including
		   unselected members and literals reached through comma operands. */
        if (static_fold && !initializer_static_is_ok(c, x->ty, x->a, &bad))
            return false;
        out->init = x->a;
        *ice = false;
        return x->a != 0;
    }
    case AstNodeKind::Cast:
        if (x->cast_kind() != AstCastKind::Nop &&
            x->cast_kind() != AstCastKind::ArrayDecay)
            return false;
        return constexpr_subobject(c, x->a, out, ice, static_fold);
    case AstNodeKind::Comma: {
        uint32_t bad = 0;

        if (!static_fold ||
            !initializer_static_is_ok(c, node_at(c, x->a)->ty, x->a, &bad))
            return false;
        *ice = false;
        return constexpr_subobject(c, x->b, out, ice, static_fold);
    }
    case AstNodeKind::Member: {
        if (!constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !constexpr_object_unwrap(c, &obj, ice))
            return false;
        if (obj.raw) {
            const Field *f = node_member_field(c, x);

            if (type_at(c, obj.ty)->kind != AstTypeKind::Struct ||
                f->bitfield || (f->off & 7))
                return false;
            *out = obj;
            out->raw_at += f->off / 8;
            out->ty = f->ty;
            return true;
        }
        uint32_t init = obj.init;
        if (!init || node_at(c, init)->op == AstNodeKind::Zero)
            return true;
        if (node_at(c, init)->op == AstNodeKind::Complex && x->c < 2) {
            if (x->c) {
                out->init = node_at(c, init)->b;
            } else {
                out->init = node_at(c, init)->a;
            }
            return true;
        }
        if (node_at(c, init)->op != AstNodeKind::Initializer ||
            node_at(c, init)->aux == 1 || x->c >= node_at(c, init)->c ||
            (node_at(c, init)->aux == 2 && node_at(c, init)->a != x->c))
            return false;
        out->init = c->lists[node_at(c, init)->b + x->c];
        return true;
    }
    case AstNodeKind::Index: {
        Value v{};

        if (!constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !constexpr_object_unwrap(c, &obj, ice) ||
            !constant_eval(c, x->b, &v) || v.kind != ValueKind::Integer ||
            v.i < 0 ||
            static_cast<U128>(v.i) >=
                static_cast<U128>(type_array_length(c, obj.ty)))
            return false;
        if (obj.raw) {
            AstQualifiedType elem = type_at(c, obj.ty)->base;

            *out = obj;
            out->raw_at += static_cast<uint64_t>(v.i) * type_size(c, elem);
            out->ty = elem;
            return true;
        }
        uint32_t init = obj.init;
        if (!init || node_at(c, init)->op == AstNodeKind::Zero)
            return true;
        if (node_at(c, init)->op == AstNodeKind::String) {
            const Cstr *str = &c->strs[node_at(c, init)->a];
            I128 value = 0;

            if (static_cast<U128>(v.i) >= str->n)
                return false;
            for (unsigned k = 0; k < str->esz; k++)
                value |= static_cast<I128>(static_cast<unsigned char>(
                             str->s[static_cast<size_t>(v.i) * str->esz + k]))
                         << (8 * k);
            out->integer = constant_truncate(c, value, x->ty);
            return true;
        }
        if (node_at(c, init)->op != AstNodeKind::Initializer ||
            node_at(c, init)->aux != 1)
            return false;
        const uint32_t *a = &c->lists[node_at(c, init)->b];

        for (uint32_t i = 0; i < node_at(c, init)->c; i++)
            if (static_cast<U128>(v.i) >= a[3 * i] &&
                static_cast<U128>(v.i) <= a[3 * i + 1]) {
                out->init = a[3 * i + 2];
                return true;
            }
        return true;
    }
    default:
        return false;
    }
}

/* Read-only aggregate initializer selection for static data. This does not
   certify an ordinary const variable as constexpr or permit inactive unions. */
bool initializer_subobject_find(Unit *unit, uint32_t n, uint32_t *init)
{
    Context *c = context_of(unit);
    ConstexprObject obj{};
    bool ice = true, indexed = false;
    uint32_t root = n;

    if (port::stack_guard_low() || (node_at(c, n)->op != AstNodeKind::Member &&
                                    node_at(c, n)->op != AstNodeKind::Index))
        return false;
    while (node_at(c, root)->op == AstNodeKind::Member ||
           node_at(c, root)->op == AstNodeKind::Index ||
           node_at(c, root)->op == AstNodeKind::Cast) {
        indexed |= node_at(c, root)->op == AstNodeKind::Index;
        root = node_at(c, root)->a;
    }
    /* Clang accepts compound-literal member selection here, but not an
	   indexed array compound literal. C23 constexpr arrays stay separate. */
    if (indexed && node_at(c, root)->op == AstNodeKind::CompoundLiteral)
        return false;
    if (!constexpr_subobject(c, n, &obj, &ice, true) || obj.init == n ||
        obj.raw || (!obj.init && obj.integer))
        return false;
    *init = obj.init;
    return true;
}

static bool constexpr_value(Context *c, uint32_t n, Value *v)
{
    ConstexprObject obj{};
    uint32_t root = n;
    bool ice = true;

    while (node_at(c, root)->op == AstNodeKind::Member ||
           node_at(c, root)->op == AstNodeKind::Index ||
           node_at(c, root)->op == AstNodeKind::Cast)
        root = node_at(c, root)->a;
    uint32_t sym =
        node_at(c, root)->op == AstNodeKind::Variable ? node_at(c, root)->a : 0;
    for (ConstantEvalGuard *p = constant_eval_path; sym && p; p = p->prev)
        if (p->owner == c && p->sym == sym)
            return false;
    ConstantEvalGuard frame = {
        .prev = constant_eval_path, .sym = sym, .owner = c};

    constant_eval_path = &frame;
    bool ok = constexpr_subobject(c, n, &obj, &ice, true) && obj.init != n;
    if (ok) {
        if (obj.raw)
            ok = constexpr_raw_scalar(c, obj, v);
        else if (obj.init)
            ok = constant_eval(c, obj.init, v);
        else {
            memset(v, 0, sizeof *v);
            if (type_is_float(c, obj.ty)) {
                v->kind = ValueKind::Float;
            } else {
                v->kind = ValueKind::Integer;
            }
            v->i = obj.integer;
            ok = type_is_scalar(c, obj.ty);
        }
    }
    constant_eval_path = frame.prev;
    if (ok)
        v->ice = ice && (v->kind == ValueKind::Integer ||
                         v->kind == ValueKind::Bitint);
    return ok;
}

/* Constant-initializer grammar. Ordinary const variables can be folded as an
   extension elsewhere, but cannot make a constexpr definition valid. */
bool constexpr_initializer_is_ok(Context *c, uint32_t n)
{
    Value v{};
    ConstexprObject obj{};
    bool ice = true;

    if (!n)
        return true;
    const Node *x = node_at(c, n);
    if (node_is_error(c, n))
        return true;
    if (bit_cast_vector_is_constant(c, n))
        return true;
    switch (x->op) {
    case AstNodeKind::Number:
    case AstNodeKind::BitintNumber:
        return !(x->aux & AstNumberNotConstexpr);
    case AstNodeKind::FloatNumber:
    case AstNodeKind::Zero:
    case AstNodeKind::String:
        return true;
    case AstNodeKind::Initializer: {
        const uint32_t *a = &c->lists[x->b];

        for (uint32_t i = 0; i < x->c; i++) {
            if (x->aux == 2 && i != x->a)
                continue;
            uint32_t selected = x->aux == 1 ? 3 * i + 2 : i;
            if (!constexpr_initializer_is_ok(c, a[selected]))
                return false;
        }
        return true;
    }
    case AstNodeKind::Variable: {
        for (ConstantEvalGuard *p = constant_eval_path; p; p = p->prev)
            if (p->owner == c && p->sym == x->a)
                return false;
        ConstantEvalGuard frame = {
            .prev = constant_eval_path, .sym = x->a, .owner = c};

        constant_eval_path = &frame;
        bool ok = constexpr_subobject(c, n, &obj, &ice, false) &&
                  obj.init != n && constexpr_initializer_is_ok(c, obj.init);
        constant_eval_path = frame.prev;
        return ok;
    }
    case AstNodeKind::Member:
    case AstNodeKind::Index:
        if (bit_cast_is_constant(c, n))
            return true;
        return constant_eval(c, n, &v) &&
               constexpr_subobject(c, n, &obj, &ice, false) && obj.init != n &&
               constexpr_initializer_is_ok(c, obj.init);
    case AstNodeKind::CompoundLiteral:
        return constexpr_initializer_is_ok(c, x->a);
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
        if (x->op == AstNodeKind::Cast &&
            x->cast_kind() == AstCastKind::BitCast)
            return bit_cast_is_constant(c, n);
        return constexpr_initializer_is_ok(c, x->a) && constant_eval(c, n, &v);
    case AstNodeKind::Binary:
        return constexpr_initializer_is_ok(c, x->a) &&
               constexpr_initializer_is_ok(c, x->b) && constant_eval(c, n, &v);
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
        if (!constexpr_initializer_is_ok(c, x->a) ||
            !constant_eval(c, x->a, &v))
            return false;
        if ((v.kind == ValueKind::Integer &&
             (v.i != 0) == (x->op == AstNodeKind::LogicalOr)) ||
            ((v.kind == ValueKind::Float || v.kind == ValueKind::Bitint) &&
             value_is_nonzero(c, &v) == (x->op == AstNodeKind::LogicalOr)))
            return true;
        return constexpr_initializer_is_ok(c, x->b) && constant_eval(c, n, &v);
    case AstNodeKind::Conditional:
        if (!constexpr_initializer_is_ok(c, x->a) ||
            !constant_eval(c, x->a, &v))
            return false;
        return constexpr_initializer_is_ok(c, (v.kind == ValueKind::Integer
                                                   ? v.i != 0
                                                   : value_is_nonzero(c, &v))
                                                  ? (x->b ? x->b : x->a)
                                                  : x->c) &&
               constant_eval(c, n, &v);
    case AstNodeKind::Complex:
        return constexpr_initializer_is_ok(c, x->a) &&
               constexpr_initializer_is_ok(c, x->b);
    case AstNodeKind::Builtin:
        return constant_eval(c, n, &v) &&
               (v.ice || x->builtin_id() == BuiltinId::Inf ||
                x->builtin_id() == BuiltinId::Inff ||
                x->builtin_id() == BuiltinId::HugeVal ||
                x->builtin_id() == BuiltinId::HugeValf ||
                x->builtin_id() == BuiltinId::Nan ||
                x->builtin_id() == BuiltinId::Nanf ||
                x->builtin_id() == BuiltinId::Nans);
    default:
        return false;
    }
}

static bool constexpr_type_is_variably_modified(Context *c, AstQualifiedType t)
{
    while (type_is_array(c, t) || type_is_pointer(c, t)) {
        if (type_at(c, t)->flags & AstTypeFlagVla)
            return true;
        t = type_at(c, t)->base;
    }
    return false;
}

/* Constraints apply recursively to array elements and aggregate members, but
   not through pointers: pointer-to-volatile is a valid constexpr null pointer. */
bool constexpr_type_is_valid(Context *c, AstQualifiedType t)
{
    if ((ast_type_qualifiers(t) &
         (AstQualifierVolatile | AstQualifierRestrict)) ||
        (type_at(c, t)->flags & AstTypeFlagAtomic) ||
        constexpr_type_is_variably_modified(c, t))
        return false;
    if (type_is_array(c, t))
        return constexpr_type_is_valid(c, type_at(c, t)->base);
    if (type_is_record(c, t)) {
        const Tag *r = &c->types.tags[type_at(c, t)->aux];

        for (const auto &entry : r->fields_range())
            if (!constexpr_type_is_valid(c, entry.ty))
                return false;
    }
    return true;
}

/* Called before the implicit initialization conversion, so an explicit cast
   remains a deliberate rounding/truncation in the source expression. */
void constexpr_conversion_check(Context *c, uint32_t n, AstQualifiedType to)
{
    AstQualifiedType from = node_at(c, n)->ty;
    Value a{}, b{};
    bool exact = true;

    if (type_is_pointer(c, to)) {
        if (constant_eval(c, n, &a) &&
            (a.kind == ValueKind::Address ||
             (a.kind == ValueKind::Integer && a.i != 0)))
            report_error(c, expression_location(c, n),
                         "constexpr pointer initializer is not null");
        return;
    }
    if (type_is_complex(c, from) && !type_is_complex(c, to)) {
        report_error(c, expression_location(c, n),
                     "constexpr initializer for type '%s' is of type '%s'",
                     tyname(c, to), tyname(c, from));
        return;
    }
    if (!type_is_arithmetic(c, to) || !constant_eval(c, n, &a))
        return;
    if (type_is_integer(c, to) && a.kind == ValueKind::Float) {
        report_error(c, expression_location(c, n),
                     "constexpr initializer for type '%s' is of type '%s'",
                     tyname(c, to), tyname(c, from));
        return;
    }
    if (a.kind == ValueKind::Bitint)
        exact = bitint_conversion_is_exact(c, &a, from, to);
    else if (type_is_integer(c, to) && a.kind == ValueKind::Integer) {
        if (type_is_bitint(c, to)) {
            exact =
                (type_is_signed(c, to) || !type_is_signed(c, from) || a.i >= 0);
        } else {
            exact = constant_truncate(c, a.i, to) == a.i;
        }
    } else if (type_is_float(c, to) &&
               (a.kind == ValueKind::Integer || a.kind == ValueKind::Float)) {
        uint32_t converted = conversion_apply(c, n, to);

        if (!constant_eval(c, converted, &b) || b.kind != ValueKind::Float)
            return;
        U128 aq = constant_float128_get(&a, type_is_signed(c, from)),
             bq = constant_float128_get(&b, true);

        exact =
            (common::softfloat_is_nan(aq) && common::softfloat_is_nan(bq)) ||
            common::softfloat_compare(aq, bq) == 0;
        if (common::softfloat_is_nan(aq) &&
            !(aq & (static_cast<U128>(1) << 111)) &&
            type_kind(c, from) != type_kind(c, to))
            exact = false;
        if (a.kind == ValueKind::Integer) {
            U128 magnitude = type_is_signed(c, from) && a.i < 0
                                 ? static_cast<U128>(0) - static_cast<U128>(a.i)
                                 : static_cast<U128>(a.i);
            unsigned bits = 128u - static_cast<unsigned>(
                                       count_leading_zeros_128(magnitude, 128));
            unsigned precision =
                type_kind(c, to) == AstTypeKind::Float16    ? 11
                : type_kind(c, to) == AstTypeKind::Bfloat16 ? 8
                : type_kind(c, to) == AstTypeKind::Float    ? 24
                : type_kind(c, to) == AstTypeKind::Double
                    ? 53
                    : static_cast<unsigned>(float_precision_bits(c, to)) + 1;

            /* Converting back can saturate at an integer endpoint and conceal rounding. */
            if (bits > precision &&
                (magnitude &
                 ((static_cast<U128>(1) << (bits - precision)) - 1)))
                exact = false;
        }
    }
    if (!exact) {
        common::OwnedBuffer value;
        if (a.kind == ValueKind::Bitint)
            bitint_value_format(c, &a, from, value.get());
        else {
            std::array<char, 96> text;
            if (a.kind == ValueKind::Integer)
                format_i128(text.data(), text.size(), a.i);
            else
                snprintf(text.data(), text.size(), "%.9g", a.f);
            common::print(value.get(), text.data());
        }
        report_error(c, expression_location(c, n),
                     "constexpr initializer evaluates to %s which is not "
                     "exactly representable in type '%s'",
                     value.data(), tyname(c, to));
    }
}

/* The element, of `size` bytes, `index` elements from the address `at` on: of
   a string literal, or of a constant array with an initializer.  False: it is
   not constant, or there is none. */
static bool constant_element_read(Context *c, const Value &at, size_t size,
                                  U128 index, uint64_t *element)
{
    if (at.kind != ValueKind::Address || at.label || at.sublabel || at.i < 0)
        return false;
    uint32_t literal = at.str, list = 0;
    U128 count = 0;
    size_t element_size = 0;
    if (at.sym) {
        const Sym *s = &c->syms[at.sym];
        if (!type_is_array(c, s->ty) || !s->body || value_is_weak(c, &at) ||
            (s->flags & AstSymbolFlagInvalid))
            return false;
        const AstQualifiedType of = type_at(c, s->ty)->base;
        if (((ast_type_qualifiers(s->ty) | ast_type_qualifiers(of)) &
             (AstQualifierConst | AstQualifierVolatile)) != AstQualifierConst ||
            !type_is_integer(c, of))
            return false;
        const Node *body = node_at(c, s->body);
        if (body->op == AstNodeKind::String)
            literal = body->a + 1;
        /* (a search reads the list once for each element) */
        else if (body->op == AstNodeKind::Initializer && body->aux == 1 &&
                 body->c <= 1024)
            list = s->body;
        count = type_array_length(c, s->ty);
        element_size = type_size(c, of);
    } else if (literal) {
        count = c->strs[literal - 1].n;
        element_size = c->strs[literal - 1].esz;
    }
    const U128 offset = static_cast<U128>(at.i);
    if ((!literal && !list) || size != element_size || offset % size ||
        offset / size >= count || index >= count - offset / size)
        return false;
    *element = 0;
    index += offset / size;
    if (literal) {
        const Cstr &string = c->strs[literal - 1];
        if (index < string.n) /* little endian */
            memcpy(element, string.s + static_cast<size_t>(index) * size, size);
        return true;
    }
    const Node *body = node_at(c, list);
    const uint32_t *range = &c->lists[body->b];
    for (uint32_t i = 0; i < body->c; i++, range += 3) {
        if (index < range[0] || index > range[1])
            continue;
        Value v{};
        if (!constant_eval(c, range[2], &v) || v.kind != ValueKind::Integer)
            return false;
        *element = static_cast<uint64_t>(v.i);
        if (size < 8)
            *element &= (1ULL << (8 * size)) - 1;
        return true;
    }
    return true;
}

/* strlen, strcmp, strchr, memcmp, memchr and those of wide characters, on
   constant arrays */
bool library_string_fold(Context *c, int op, const Node *x, Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    const bool measures = op == VfoldStrlen || op == VfoldWcslen;
    const bool searches = op == VfoldStrchr || op == VfoldWcschr ||
                          op == VfoldMemchr || op == VfoldWmemchr;
    const bool terminated = op != VfoldMemcmp && op != VfoldMemchr &&
                            op != VfoldWmemcmp && op != VfoldWmemchr;
    const bool bounded =
        !terminated || op == VfoldStrncmp || op == VfoldWcsncmp;
    Value a{}, b{}, n{};

    if (x->c != 1U + !measures + bounded || !constant_eval(c, arg[0], &a) ||
        (!measures && !constant_eval(c, arg[1], &b)) ||
        (bounded &&
         (!constant_eval(c, arg[2], &n) || n.kind != ValueKind::Integer)))
        return false;
    const AstQualifiedType element = type_at(c, node_at(c, arg[0])->ty)->base;
    const bool wide = op == VfoldWcslen || op == VfoldWmemcmp ||
                      op == VfoldWmemchr || op == VfoldWcscmp ||
                      op == VfoldWcsncmp || op == VfoldWcschr;
    const size_t size = wide && element ? type_size(c, element) : 1;
    /* (the narrow functions compare unsigned characters) */
    const uint64_t sign =
        wide && type_is_signed(c, element) ? 1ULL << (8 * size - 1) : 0;
    U128 limit = ~static_cast<U128>(0);

    if (!size || size > 4 || (searches && b.kind != ValueKind::Integer))
        return false;
    if (bounded)
        limit = static_cast<U128>(n.i);
    *v = {.kind = ValueKind::Integer, .ice = !bounded || n.ice};
    for (U128 i = 0; i < limit; i++) {
        uint64_t p = 0,
                 q = static_cast<uint64_t>(b.i) & ((1ULL << (8 * size)) - 1);
        if (!constant_element_read(c, a, size, i, &p) ||
            (!measures && !searches &&
             !constant_element_read(c, b, size, i, &q)))
            return false; /* reads past an array: not a constant */
        if (searches && p == q) {
            *v = a;
            v->i += static_cast<I128>(i * size);
            v->ice = false;
            return true;
        }
        if (!measures && !searches && p != q) {
            v->i = (p ^ sign) < (q ^ sign) ? -1 : 1;
            return true;
        }
        if (terminated && !p) {
            if (measures)
                v->i = static_cast<I128>(i);
            return true;
        }
    }
    return true;
}

/*
 * A call of a C library function that clang folds as the builtin it is: the
 * fold table's row for __builtin_NAME (frontend/builtin-fold.h) says whether
 * the C front end evaluates it and which operation it is.  Only a call of
 * the library's own extern function counts, as the declared one is not
 * known to be the library's.
 */
static bool library_call_fold(Context *c, const Node *x, Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    uint32_t f = x->a;
    std::array<char, 64> spelling;
    const VfoldRow *row = {};
    Value a{};
    const char *nm = {};
    int l = 0;

    while (node_at(c, f)->op == AstNodeKind::Cast ||
           node_at(c, f)->op == AstNodeKind::Address)
        f = node_at(c, f)->a;
    if (node_at(c, f)->op != AstNodeKind::Variable ||
        (c->syms[node_at(c, f)->a].kind != AstSymbolKind::Function &&
         c->syms[node_at(c, f)->a].kind != AstSymbolKind::Builtin) ||
        c->syms[node_at(c, f)->a].sc == AstStorageClass::Static)
        return false;
    if (c->syms[node_at(c, f)->a].kind == AstSymbolKind::Builtin) {
        nm = builtin_table_get()[c->syms[node_at(c, f)->a].val].name;
        l = static_cast<int>(strlen(nm));
    } else {
        nm = identifier_name(c->syms[node_at(c, f)->a].name, &l);
    }
    if (l < 2 || l > 40)
        return false;
    const bool builtin = l > 10 && !memcmp(nm, "__builtin_", 10);
    if (builtin) {
        row = vfold_find(nm,
                         static_cast<size_t>(l)); /* the builtin's own symbol */
    } else {
        if (!builtin_is_enabled(c->o, nm, static_cast<size_t>(l)))
            return false;
        memcpy(spelling.data(), "__builtin_", 10);
        memcpy(spelling.data() + 10, nm, static_cast<size_t>(l));
        row = vfold_find(spelling.data(), static_cast<size_t>(l) + 10);
    }
    if (!vfold_in_language(row, 0))
        return false;
    switch (row->op) {
    case VfoldStrlen:
    case VfoldWcslen:
        if (!library_string_fold(c, row->op, x, v))
            return false;
        v->ice = builtin;
        return true;
    case VfoldStrcmp:
    case VfoldStrncmp:
    case VfoldMemcmp:
    case VfoldMemchr:
    case VfoldWmemcmp:
    case VfoldWmemchr:
    case VfoldWcscmp:
    case VfoldWcsncmp:
    case VfoldStrchr:
    case VfoldWcschr:
        return library_string_fold(c, row->op, x, v);
    case VfoldFmin:
    case VfoldFmax:
    case VfoldFminimumNum:
    case VfoldFmaximumNum: {
        Value b{};
        /* (clang folds the builtin, not the library's name) */
        if (!builtin || x->c != 2 || !constant_eval(c, arg[0], &a) ||
            !constant_eval(c, arg[1], &b) || a.kind != ValueKind::Float ||
            b.kind != ValueKind::Float)
            return false;
        constant_float_set(c, v,
                           frontend::fold_float_extremum(
                               row->op, constant_float128_get(&a, true),
                               constant_float128_get(&b, true)),
                           x->ty);
        return true;
    }
    case VfoldAbsolute: {
        U128 magnitude = 0;

        if (x->c != 1 || !constant_eval(c, arg[0], &a) ||
            a.kind != ValueKind::Integer ||
            !vfold_integer(
                VfoldAbsolute, static_cast<U128>(a.i),
                static_cast<unsigned>(type_size(c, node_at(c, arg[0])->ty)) * 8,
                &magnitude))
            return false;
        v->kind = ValueKind::Integer;
        v->ice = a.ice;
        v->i = constant_truncate(c, static_cast<I128>(magnitude), x->ty);
        return true;
    }
    default:
        return false;
    }
}

bool constant_eval(Context *c, uint32_t n, Value *v)
{
    const Node *x = node_at(c, n);
    Value a{}, b{};

    memset(v, 0, sizeof(*v));
    if (x->op == AstNodeKind::BitintNumber ||
        ((x->op == AstNodeKind::Cast || x->op == AstNodeKind::Unary) &&
         (type_is_bitint(c, x->ty) ||
          type_is_bitint(c, node_at(c, x->a)->ty))) ||
        (x->op == AstNodeKind::Binary &&
         (type_is_bitint(c, node_at(c, x->a)->ty) ||
          type_is_bitint(c, node_at(c, x->b)->ty))))
        return bitint_read_eval(c, n, v);
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
    /* the parser's stack check bounds the nesting (cc_cast_expression_parse); ASan's frames make
	   this recursion's larger than the parser's (vcc-stress ternary-100k) */
    if (port::stack_guard_low())
        return false;
#endif
#endif
    switch (x->op) {
    case AstNodeKind::Number:
        v->kind = ValueKind::Integer;
        v->i = c->ipool[x->a];
        v->ice = !(x->aux & AstNumberNotIce);
        return true;
    case AstNodeKind::FloatNumber:
        v->kind = ValueKind::Float;
        v->f = c->fpool[x->a];
        if (type_is_float128(c, x->ty))
            v->q = float_pool_float128(c, x->a), v->ld = true;
        v->ice = true; /* only as the operand of a cast; arithmetic clears it */
        return true;
    case AstNodeKind::Zero: {
        if (type_is_float(c, x->ty)) {
            v->kind = ValueKind::Float;
        } else {
            v->kind = ValueKind::Integer;
        }
    }
        v->ice = true;
        return type_is_scalar(c, x->ty);
    case AstNodeKind::Member:
        return constexpr_value(c, n, v) || bit_cast_value(c, n, v);
    case AstNodeKind::Variable: {
        /* a const integer variable with a constant initializer folds (not an ICE) */
        const Sym *s = &c->syms[x->a];

        if (s->kind == AstSymbolKind::Variable &&
            (ast_type_qualifiers(s->ty) &
             (AstQualifierConst | AstQualifierVolatile)) == AstQualifierConst &&
            (type_is_integer(c, s->ty) ||
             (s->flags & AstSymbolFlagConstexpr)) &&
            s->body && !(s->flags & AstSymbolFlagInvalid)) {
            for (ConstantEvalGuard *p = constant_eval_path; p; p = p->prev)
                if (p->owner == c && p->sym == x->a)
                    return false;
            ConstantEvalGuard frame = {
                .prev = constant_eval_path, .sym = x->a, .owner = c};

            constant_eval_path = &frame;
            bool ok = constant_eval(c, s->body, v) &&
                      (v->kind == ValueKind::Integer ||
                       v->kind == ValueKind::Bitint ||
                       (s->flags & AstSymbolFlagConstexpr));
            constant_eval_path = frame.prev;
            if (ok) {
                v->ice = (s->flags & AstSymbolFlagConstexpr) &&
                         (v->kind == ValueKind::Integer ||
                          v->kind == ValueKind::Bitint);
                return true;
            }
        }
        return false;
    }
    case AstNodeKind::Cast: {
        AstQualifiedType to = x->ty;

        switch (x->cast_kind()) {
        case AstCastKind::ArrayDecay:
        case AstCastKind::FunctionDecay:
            return constant_eval_address(c, x->a, v);
        case AstCastKind::Void:
            return false;
        case AstCastKind::NullPointer:
            v->kind = ValueKind::Integer;
            v->ice = constant_eval(c, x->a, &a) && a.ice;
            return true;
        case AstCastKind::BitCast:
            return bit_cast_value(c, n, v);
        case AstCastKind::Union:
        case AstCastKind::Splat:
            return false;
        default:
            break;
        }
        if (!constant_eval(c, x->a, &a))
            return false;
        *v = a;
        switch (x->cast_kind()) {
        case AstCastKind::Nop:
            if (a.kind == ValueKind::Integer && !type_is_pointer(c, to))
                v->i = constant_truncate(c, a.i, to);
            return true;
        case AstCastKind::Integer:
            if (a.kind == ValueKind::Address && a.sublabel &&
                type_size(c, to) >= 4)
                return true; /* a label difference, as a 4- or 8-byte word */
            if (a.kind != ValueKind::Integer)
                return false;
            v->i = constant_truncate(c, a.i, to);
            return true;
        case AstCastKind::Bool:
            v->kind = ValueKind::Integer;
            if (a.kind == ValueKind::Integer)
                v->i = a.i != 0;
            else if (a.kind == ValueKind::Float)
                v->i = value_is_nonzero(c, &a),
                v->ice = constant_is_float_literal(c, x->a);
            else if (value_is_weak(c, &a))
                return false;
            else
                v->i = 1,
                v->ice = false; /* address of an object is never null */
            v->sym = v->str = v->label = 0;
            return true;
        case AstCastKind::IntegerToFloat:
            if (a.kind != ValueKind::Integer)
                return false;
            return constant_number_convert(c, v, node_at(c, x->a)->ty, to);
        case AstCastKind::FloatToInteger:
            if (a.kind != ValueKind::Float)
                return false;
            if (!constant_number_convert(c, v, node_at(c, x->a)->ty, to))
                return false;
            v->ice = constant_is_float_literal(c, x->a);
            return true;
        case AstCastKind::FloatToFloat:
            if (a.kind != ValueKind::Float)
                return false;
            v->ice = false;
            return constant_number_convert(c, v, node_at(c, x->a)->ty, to);
        case AstCastKind::PointerToInteger:
            v->ice = false;
            if (a.kind == ValueKind::Integer)
                v->i = constant_truncate(c, a.i, to);
            else if (!holds_address(c, to))
                return false;
            return true;
        case AstCastKind::IntegerToPointer:
            if (a.kind == ValueKind::Integer)
                v->i = static_cast<I128>(static_cast<uint64_t>(a.i));
            /* (void *)ICE stays an ICE for null pointer constant purposes */
            return true;
        case AstCastKind::PointerToPointer:
            return true;
        default:
            break;
        }
        return false;
    }
    case AstNodeKind::Unary:
        if (!constant_eval(c, x->a, &a))
            return false;
        *v = a;
        if (a.kind == ValueKind::Float) {
            v->ice = false;
            if (x->aux == lex::LexTokenMinus)
                v->f = -a.f, v->q = a.q ^ Q_SIGN;
            else if (x->aux == lex::LexTokenExclamation)
                v->kind = ValueKind::Integer, v->i = !value_is_nonzero(c, &a),
                v->ld = false;
            return true;
        }
        if (a.kind == ValueKind::Address) {
            if (x->aux == lex::LexTokenExclamation && !value_is_weak(c, &a)) {
                v->kind = ValueKind::Integer, v->i = 0, v->ice = false,
                v->sym = v->str = v->label = 0;
                return true;
            }
            return false;
        }
        switch (x->aux) {
        case lex::LexTokenMinus:
        case lex::LexTokenTilde: {
            common::IntegerOperation operation =
                common::IntegerOperation::Complement;
            if (x->aux == lex::LexTokenMinus)
                operation = common::IntegerOperation::Negate;
            v->i = constant_truncate(
                c,
                common::integer_operate(operation,
                                        constant_integer_type(c, x->ty), a.i, 0)
                    .value,
                x->ty);
            break;
        }
        case lex::LexTokenExclamation:
            v->i = a.i == 0;
            break;
        }
        return true;
    case AstNodeKind::CompoundLiteral: /* (T){ v } of scalar type: its value */
        if (!type_is_scalar(c, x->ty) || !x->a)
            return false;
        if (node_at(c, x->a)->op == AstNodeKind::Initializer)
            return false;
        if (!constant_eval(c, x->a, v))
            return false;
        v->ice = false;
        return true;
    case cc::AstNodeKind::
        Call: /* abs(-3), strlen("literal"): clang folds the library builtin */
        return library_call_fold(c, x, v);
    case AstNodeKind::Binary: {
        int op = x->aux;
        AstQualifiedType lt = node_at(c, x->a)->ty, rt = 0;

        if (!constant_eval(c, x->a, &a) || !constant_eval(c, x->b, &b))
            return false;
        rt = node_at(c, x->b)->ty;
        v->kind = ValueKind::Integer;
        v->ice = a.ice && b.ice;
        /* pointer arithmetic and comparisons */
        if (type_is_pointer(c, lt) || type_is_pointer(c, rt) ||
            a.kind == ValueKind::Address || b.kind == ValueKind::Address) {
            v->ice = false;
            if (type_is_pointer(c, x->ty)) { /* ptr +- int */
                const Value *pv = type_is_pointer(c, lt) ? &a : &b,
                            *iv = type_is_pointer(c, lt) ? &b : &a;
                uint64_t es =
                    pointer_element_size(c, type_is_pointer(c, lt) ? lt : rt);

                if (iv->kind != ValueKind::Integer)
                    return false;
                *v = *pv;
                v->ice = false;
                v->i += (op == lex::LexTokenMinus ? -iv->i : iv->i) *
                        static_cast<I128>(es);
                return true;
            }
            if (op == lex::LexTokenMinus && type_is_pointer(c, lt) &&
                type_is_pointer(c, rt) && a.kind == ValueKind::Address &&
                b.kind == ValueKind::Address && a.label && b.label &&
                a.label != b.label && !a.sublabel && !b.sublabel) {
                /* &&l1 - &&l0 */
                *v = a;
                v->ice = false;
                v->sublabel = b.label;
                v->i = a.i - b.i;
                return true;
            }
            if (op == lex::LexTokenMinus && type_is_pointer(c, lt) &&
                type_is_pointer(c, rt)) {
                if (a.kind != b.kind || a.sym != b.sym || a.str != b.str ||
                    a.label != b.label)
                    return false;
                v->i = (a.i - b.i) /
                       static_cast<I128>(pointer_element_size(c, lt));
                return true;
            }
            /* an address cast to an integer of its size, plus or minus an integer: a relocation */
            if ((op == lex::LexTokenPlus || op == lex::LexTokenMinus) &&
                type_size(c, x->ty) == pointer_size(c) &&
                ((a.kind == ValueKind::Address &&
                  b.kind == ValueKind::Integer) ||
                 (op == lex::LexTokenPlus && a.kind == ValueKind::Integer &&
                  b.kind == ValueKind::Address))) {
                const Value *pv = a.kind == ValueKind::Address ? &a : &b,
                            *iv = a.kind == ValueKind::Address ? &b : &a;
                I128 d = op == lex::LexTokenMinus ? -iv->i : iv->i;

                *v = *pv;
                v->ice = false;
                v->i += d;
                return true;
            }
            /* comparison */
            if (a.kind == ValueKind::Address || b.kind == ValueKind::Address) {
                bool same = a.kind == b.kind && a.sym == b.sym &&
                            a.str == b.str && a.label == b.label;

                if (!same) {
                    /* &obj vs null */
                    if (((a.kind == ValueKind::Integer && a.i == 0) ||
                         (b.kind == ValueKind::Integer && b.i == 0)) &&
                        !value_is_weak(c, &a) && !value_is_weak(c, &b)) {
                        if (op == lex::LexTokenEqualEqual) {
                            v->i = 0;
                            return true;
                        }
                        if (op == lex::LexTokenExclamationEqual) {
                            v->i = 1;
                            return true;
                        }
                    }
                    return false;
                }
            }
            switch (op) {
            case lex::LexTokenEqualEqual:
                v->i = a.i == b.i;
                return true;
            case lex::LexTokenExclamationEqual:
                v->i = a.i != b.i;
                return true;
            case lex::LexTokenLess:
                v->i = static_cast<U128>(a.i) < static_cast<U128>(b.i);
                return true;
            case lex::LexTokenLessEqual:
                v->i = static_cast<U128>(a.i) <= static_cast<U128>(b.i);
                return true;
            case lex::LexTokenGreater:
                v->i = static_cast<U128>(a.i) > static_cast<U128>(b.i);
                return true;
            case lex::LexTokenGreaterEqual:
                v->i = static_cast<U128>(a.i) >= static_cast<U128>(b.i);
                return true;
            case lex::LexTokenAmpersand:
            case lex::LexTokenPipe:
            case lex::LexTokenCaret:
            case lex::LexTokenPlus:
            case lex::LexTokenMinus:
                if (a.kind == ValueKind::Integer &&
                    b.kind == ValueKind::Integer)
                    break; /* integers cast from pointers */
                return false;
            default:
                return false;
            }
        }
        if (a.kind == ValueKind::Float || b.kind == ValueKind::Float) {
            v->ice = false;
            return constant_float_binary(c, x, &a, &b, v);
        }
        return constant_integer_binary(c, x, a.i, b.i, v);
    }
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr: {

        if (!constant_eval(c, x->a, &a))
            return false;
        if (value_is_weak(c, &a))
            return false;
        bool t = a.kind == ValueKind::Integer ? a.i != 0
                 : a.kind == ValueKind::Float || a.kind == ValueKind::Bitint
                     ? value_is_nonzero(c, &a)
                     : true;
        v->kind = ValueKind::Integer;
        if (a.kind == ValueKind::Address)
            a.ice = false;
        if ((x->op == AstNodeKind::LogicalAnd && !t) ||
            (x->op == AstNodeKind::LogicalOr && t)) {
            v->i = x->op == AstNodeKind::LogicalOr;
            v->ice = a.ice;
            return true;
        }
        if (!constant_eval(c, x->b, &b) || value_is_weak(c, &b))
            return false;
        if (b.kind == ValueKind::Integer) {
            v->i = static_cast<I128>(b.i != 0);
        } else if (b.kind == ValueKind::Float || b.kind == ValueKind::Bitint) {
            v->i = static_cast<I128>(value_is_nonzero(c, &b));
        } else {
            v->i = 1;
        }
        v->ice = a.ice && b.ice && b.kind != ValueKind::Address;
        return true;
    }
    case AstNodeKind::Conditional: {
        bool t = false, ice = false;

        if (!constant_eval(c, x->a, &a))
            return false;
        if (value_is_weak(c, &a))
            return false;
        if (a.kind == ValueKind::Integer) {
            t = a.i != 0;
        } else if (a.kind == ValueKind::Float || a.kind == ValueKind::Bitint) {
            t = value_is_nonzero(c, &a);
        } else {
            t = true;
        }
        ice = a.ice && a.kind != ValueKind::Address;
        if (!x->b) { /* a ?: c */
            if (t) {
                *v = a;
                return true;
            }
            if (!constant_eval(c, x->c, v))
                return false;
            v->ice = v->ice && ice;
            return true;
        }
        uint32_t selected = t ? x->b : x->c;
        if (!constant_eval(c, selected, v))
            return false;
        v->ice = v->ice && ice;
        return true;
    }
    case AstNodeKind::Comma:
        if (!constant_eval(c, x->b, v))
            return false;
        v->ice = false;
        return true;
    case AstNodeKind::Address:
        if (node_at(c, x->a)->op == AstNodeKind::LabelAddress)
            return constant_eval(c, x->a, v);
        return constant_eval_address(c, x->a, v);
    case AstNodeKind::LabelAddress:
        v->kind = ValueKind::Address;
        v->label = x->a + 1;
        return true;
    case AstNodeKind::Index:
    case AstNodeKind::Dereference: {
        if (x->op == AstNodeKind::Index &&
            (constexpr_value(c, n, v) || bit_cast_value(c, n, v)))
            return true;
        /* "abc"[1], *"abc": an element of a string literal or of a
           constant array folds (clang) */
        const size_t sz = type_is_integer(c, x->ty) ? type_size(c, x->ty) : 0;
        uint64_t element = 0;

        if (!sz || sz > 8 || !constant_eval_address(c, n, &a) ||
            !constant_element_read(c, a, sz, 0, &element))
            return false;
        v->kind = ValueKind::Integer;
        v->i = constant_truncate(c, static_cast<I128>(element), x->ty);
        v->ice = false;
        return true;
    }
    case AstNodeKind::Builtin:
        return builtin_fold(c, x, v);
    default:
        return false;
    }
}

/* is n a null pointer constant (C11 6.3.2.3p3, clang: ICE or (void *)ICE) */
bool expression_is_null_pointer_constant(Context *c, uint32_t n)
{
    const Node *x = node_at(c, n);
    Value v{};

    if (type_is_integer(c, x->ty))
        return constant_eval(c, n, &v) && v.kind == ValueKind::Integer &&
               v.ice && v.i == 0;
    if (type_is_pointer(c, x->ty) && x->op == AstNodeKind::Cast &&
        (x->cast_kind() == AstCastKind::IntegerToPointer ||
         x->cast_kind() == AstCastKind::NullPointer ||
         x->cast_kind() == AstCastKind::PointerToPointer)) {
        AstQualifiedType pt = type_at(c, x->ty)->base;

        if (type_kind(c, pt) != AstTypeKind::Void || ast_type_qualifiers(pt))
            return false;
        if (x->cast_kind() == AstCastKind::PointerToPointer)
            return expression_is_null_pointer_constant(c, x->a);
        return constant_eval(c, n, &v) && v.kind == ValueKind::Integer &&
               v.ice && v.i == 0;
    }
    return false;
}

/* int value of a constant expression (array sizes, widths, cases, enums) */
bool constant_integer(Context *c, uint32_t n, I128 *out)
{
    Value v{};

    if (!constant_eval(c, n, &v) || v.kind != ValueKind::Integer)
        return false;
    *out = v.i;
    return true;
}

} // namespace cc

} // extern "C++"
