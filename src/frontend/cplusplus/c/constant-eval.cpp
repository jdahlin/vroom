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
static bool holds_address(cc::Context *c, cc::AstQualifiedType t)
{
    const uint64_t size = cc::type_size(c, t);

    if (cc::target_is_ilp32(c))
        return size == cc::pointer_size(c);
    return size >= cc::pointer_size(c);
}

static common::IntegerType constant_integer_type(cc::Context *c,
                                                 cc::AstQualifiedType t)
{
    return {.bits = cc::type_integer_bits(c, t),
            .is_signed = cc::type_is_signed(c, t)};
}

I128 constant_truncate(cc::Context *c, I128 v, cc::AstQualifiedType t)
{
    int k = cc::type_kind(c, t);

    if (k == cc::AstTypeBool)
        return v != 0;
    if (k == cc::AstTypePointer && cc::type_size(c, t) == 4)
        return static_cast<I128>(static_cast<uint32_t>(v));
    if (k == cc::AstTypePointer)
        return static_cast<I128>(static_cast<uint64_t>(v));
    return common::integer_extend(cc::constant_integer_type(c, t),
                                  static_cast<U128>(v));
}

/* the size pointer arithmetic on `ptr` steps by: 1 for void and function pointers (GNU) */
uint64_t pointer_element_size(cc::Context *c, cc::AstQualifiedType ptr)
{
    cc::AstQualifiedType b = cc::type_at(c, ptr)->base;
    int k = cc::type_kind(c, b);

    if (k == cc::AstTypeVoid || k == cc::AstTypeFunction)
        return 1;
    return cc::type_size(c, b);
}

static bool constant_eval_address(cc::Context *c, uint32_t n, cc::Value *v);

const cc::Field *node_member_field(cc::Context *c, const cc::Node *x)
{
    return &c->types.tags[x->b].f[x->c];
}

static bool constant_eval_address(cc::Context *c, uint32_t n, cc::Value *v)
{
    const cc::Node *x = cc::node_at(c, n);

    memset(v, 0, sizeof(*v));
    switch (x->op) {
    case cc::AstNodeVariable: {
        const cc::Sym *s = &c->syms[x->a];

        if (s->kind == cc::AstSymbolFunction ||
            (s->kind == cc::AstSymbolVariable &&
             (s->flags & cc::AstSymbolFlagGlobal ||
              s->sc == cc::AstStorageStatic))) {
            v->kind = cc::CcValueAddress;
            v->sym = x->a;
            return true;
        }
        return false;
    }
    case cc::AstNodeString:
        v->kind = cc::CcValueAddress;
        v->str = x->a + 1;
        return true;
    case cc::AstNodeCompoundLiteral:
        if (c->syms[x->b].flags & cc::AstSymbolFlagGlobal ||
            c->syms[x->b].sc == cc::AstStorageStatic) {
            v->kind = cc::CcValueAddress;
            v->sym = x->b;
            return true;
        }
        return false;
    case cc::AstNodeMember: {
        const cc::Field *f = cc::node_member_field(c, x);

        if (f->bitfield || !cc::constant_eval_address(c, x->a, v))
            return false;
        v->i += static_cast<I128>(f->off / 8);
        v->ice = false;
        return true;
    }
    case cc::AstNodeIndex: {
        cc::Value b{};

        if (!cc::constant_eval(c, x->a, v) || !cc::constant_eval(c, x->b, &b) ||
            b.kind != cc::CcValueInteger)
            return false;
        if (v->kind != cc::CcValueAddress && v->kind != cc::CcValueInteger)
            return false;
        v->i += b.i * static_cast<I128>(cc::pointer_element_size(
                          c, cc::node_at(c, x->a)->ty));
        v->ice = false;
        return true;
    }
    case cc::AstNodeDereference:
        if (!cc::constant_eval(c, x->a, v))
            return false;
        v->ice = false;
        return v->kind == cc::CcValueAddress || v->kind == cc::CcValueInteger;
    default:
        return false;
    }
}

static bool constant_is_float_literal(cc::Context *c, uint32_t n)
{
    while (cc::node_at(c, n)->op == cc::AstNodeCast &&
           cc::node_at(c, n)->aux == cc::AstCastNop)
        n = cc::node_at(c, n)->a;
    return cc::node_at(c, n)->op == cc::AstNodeFloatNumber;
}

/* v as a double, a NaN's payload kept */
static double constant_double_of(U128 q)
{
    if (common::softfloat_is_nan(q))
        return std::bit_cast<double>(common::softfloat_nan_storage(q, 52, 11));
    return common::softfloat_to_double(q);
}

/* binary128 folding: a value is exact at that precision (ld) or a double or an integer */
static void constant_float128_set(cc::Value *v, U128 q)
{
    v->kind = cc::CcValueFloat;
    v->ld = true;
    v->q = q;
    v->f = cc::constant_double_of(q);
}
static U128 constant_float128_get(const cc::Value *v, bool sgn)
{
    if (v->kind == cc::CcValueInteger) {
        return common::softfloat_of_integer(v->i, sgn);
    }
    if (v->ld) {
        return v->q;
    }
    return common::softfloat_of_double(v->f);
}
/* nonzero, as a condition */
static bool value_is_nonzero(cc::Context *c, const cc::Value *v)
{
    if (v->kind == cc::CcValueBitint) {
        return cc::bitint_value_is_nonzero(c, v);
    }
    if (v->ld) {
        return common::softfloat_is_nonzero(v->q);
    }
    return v->f != 0;
}

common::FloatFormat constant_float_format(cc::Context *c,
                                          cc::AstQualifiedType t)
{
    if (cc::type_is_float128(c, t)) {
        if (cc::float_precision_bits(c, t) == VSOFTFLOAT_X87_80)
            return common::FloatFormat::X87Extended;
        return common::FloatFormat::Binary128;
    }
    switch (cc::type_kind(c, t)) {
    case cc::AstTypeFloat16:
        return common::FloatFormat::Binary16;
    case cc::AstTypeBfloat16:
        return common::FloatFormat::BFloat16;
    case cc::AstTypeFloat:
        return common::FloatFormat::Binary32;
    default:
        return common::FloatFormat::Binary64;
    }
}

/* x = a op b, one operand floating */
static bool constant_float_binary(cc::Context *c, const cc::Node *x,
                                  const cc::Value *a, const cc::Value *b,
                                  cc::Value *v)
{
    cc::AstQualifiedType lt = cc::node_at(c, x->a)->ty,
                         rt = cc::node_at(c, x->b)->ty;
    bool wide = a->ld || b->ld || cc::type_is_float128(c, x->ty) ||
                cc::type_is_float128(c, lt) || cc::type_is_float128(c, rt);
    common::FloatFormat format = cc::constant_float_format(c, x->ty);
    U128 l = 0, r = 0;

    if (wide) {
        int p = cc::float_precision_bits(c, lt);
        common::keep_min(p, cc::float_precision_bits(c, rt));
        format = common::FloatFormat::Binary128;
        if (p == VSOFTFLOAT_X87_80)
            format = common::FloatFormat::X87Extended;
        l = common::softfloat_to_precision(
            cc::constant_float128_get(a, cc::type_is_signed(c, lt)), p);
        r = common::softfloat_to_precision(
            cc::constant_float128_get(b, cc::type_is_signed(c, rt)), p);
    } else {
        auto operand = [](const cc::Value *o) {
            if (o->kind == cc::CcValueFloat)
                return common::softfloat_of_double(o->f);
            return common::softfloat_of_double(static_cast<double>(o->i));
        };
        l = operand(a);
        r = operand(b);
    }
    v->kind = cc::CcValueInteger;
    v->ld = false;
    common::Comparison comparison{};
    if (cc::comparison_of(x->aux, &comparison)) {
        v->i = common::float_compare(comparison, l, r);
        return true;
    }
    common::FloatOperation operation{};
    if (!cc::float_operation_of(x->aux, &operation))
        return false;
    U128 q = common::float_operate(operation, format,
                                   common::FloatRounding::NearestEven, l, r)
                 .value;
    if (wide) {
        cc::constant_float128_set(v, q);
    } else {
        v->kind = cc::CcValueFloat;
        v->f = cc::constant_double_of(q);
    }
    return true;
}

/* x = l op r on integers: signed overflow wraps (-Winteger-overflow warns
   elsewhere), a division by zero is not constant */
static bool constant_integer_binary(cc::Context *c, const cc::Node *x, I128 l,
                                    I128 r, cc::Value *v)
{
    /* the operands are converted to the common type, the left one's */
    cc::AstQualifiedType ot = cc::node_at(c, x->a)->ty;
    common::Comparison comparison{};
    common::IntegerOperation operation{};

    v->kind = cc::CcValueInteger;
    if (cc::comparison_of(x->aux, &comparison)) {
        common::IntegerType type = cc::constant_integer_type(c, ot);
        v->i = cc::constant_truncate(
            c,
            common::integer_compare(
                comparison, type.is_signed,
                common::integer_extend(type, static_cast<U128>(l)),
                common::integer_extend(type, static_cast<U128>(r))),
            x->ty);
        return true;
    }
    if (!cc::integer_operation_of(x->aux, &operation))
        return false;
    common::IntegerType type = cc::constant_integer_type(c, x->ty);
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
    v->i = cc::constant_truncate(c, result.value, x->ty);
    return true;
}

/* an address that may be null: a weak symbol's (clang: Decl::isWeak) */
static bool value_is_weak(const cc::Context *c, const cc::Value *v)
{
    return v->kind == cc::CcValueAddress && v->sym &&
           (c->syms[v->sym].flags & cc::AstSymbolFlagWeak);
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
    cc::ConstantEvalGuard *prev;
    uint32_t sym;
    cc::Context *owner;
};
static thread_local cc::ConstantEvalGuard *constant_eval_path;

/* Aggregate copies keep a reference to the source object in the AST. Follow
   only certified constant objects, with the same cycle guard as evaluation. */
static bool constexpr_unwrap(cc::Context *c, uint32_t n, uint32_t *out,
                             bool *ice)
{
    const cc::Node *x = cc::node_at(c, n);

    if (port::stack_guard_low())
        return false;
    if (x->op == cc::AstNodeCast && x->aux == cc::AstCastNop)
        return cc::constexpr_unwrap(c, x->a, out, ice);
    if (x->op == cc::AstNodeCompoundLiteral) {
        *ice = false;
        return cc::constexpr_unwrap(c, x->a, out, ice);
    }
    if (x->op == cc::AstNodeVariable) {
        const cc::Sym *s = &c->syms[x->a];

        if (!(s->flags & cc::AstSymbolFlagConstexpr) || !s->body ||
            (s->flags & cc::AstSymbolFlagInvalid))
            return false;
        for (cc::ConstantEvalGuard *p = cc::constant_eval_path; p; p = p->prev)
            if (p->owner == c && p->sym == x->a)
                return false;
        cc::ConstantEvalGuard frame = {
            .prev = cc::constant_eval_path, .sym = x->a, .owner = c};

        cc::constant_eval_path = &frame;
        bool ok = cc::constexpr_unwrap(c, s->body, out, ice);
        cc::constant_eval_path = frame.prev;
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
    cc::AstQualifiedType ty;
    I128 integer;
    const cc::RawData *raw; /* the object's bytes (a const static, no tree) */
    uint64_t raw_at;        /* byte offset of this subobject in raw */
};

/* The scalar a raw subobject holds; false for what bytes cannot say
   (relocations, bit-fields, pointers, long double). */
static bool constexpr_raw_scalar(cc::Context *c, const cc::ConstexprObject &o,
                                 cc::Value *v)
{
    uint64_t size = cc::type_size(c, o.ty);

    if (!cc::type_is_scalar(c, o.ty) || cc::type_is_pointer(c, o.ty) ||
        size == 0 || size > 8 || o.raw_at + size > o.raw->size)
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
    if (cc::type_is_float(c, o.ty))
        return false;
    v->kind = cc::CcValueInteger;
    v->i = cc::constant_truncate(c, static_cast<I128>(bits), o.ty);
    return true;
}

static bool constexpr_object_unwrap(cc::Context *c, cc::ConstexprObject *obj,
                                    bool *ice)
{
    if (!obj->init)
        return true;
    if (obj->raw)
        return true;
    if (!cc::constexpr_unwrap(c, obj->init, &obj->init, ice))
        return false;
    obj->ty = cc::node_at(c, obj->init)->ty;
    return true;
}

/* Resolve a constant aggregate subobject to the initializer which supplies it.
   Identity matters: a const object is not a C23 constexpr object. */
static bool constexpr_subobject(cc::Context *c, uint32_t n,
                                cc::ConstexprObject *out, bool *ice,
                                bool static_fold)
{
    const cc::Node *x = cc::node_at(c, n);
    cc::ConstexprObject obj{};

    *out = VCC_LITERAL(cc::ConstexprObject, .ty = x->ty);
    switch (x->op) {
    case cc::AstNodeVariable: {
        const cc::Sym *s = &c->syms[x->a];

        if ((!s->body && !s->raw) || (s->flags & cc::AstSymbolFlagInvalid) ||
            s->kind != cc::AstSymbolVariable)
            return false;
        if (!s->body &&
            (!static_fold || (s->flags & cc::AstSymbolFlagConstexpr)))
            return false;
        if (!(s->flags & cc::AstSymbolFlagConstexpr)) {
            /* clang, static data only: a read of a const, non-volatile object with an
			   initializer (clk_main[0], ca[1].index), not an ICE (int e[ci[0]] is a
			   folded VLA), not for a constexpr definition (cc_constexpr_initializer_is_ok) */
            cc::AstQualifiedType t = s->ty;
            int q = cc::ast_type_qualifiers(t);

            while (cc::type_is_array(c, t))
                t = cc::type_at(c, t)->base, q |= cc::ast_type_qualifiers(t);
            if (!static_fold ||
                (q & (cc::AstQualifierConst | cc::AstQualifierVolatile)) !=
                    cc::AstQualifierConst)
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
    case cc::AstNodeComplex:
        out->init = n;
        *ice = false;
        return true;
    case cc::AstNodeCompoundLiteral: {
        uint32_t bad = 0;

        /* Static folding must validate the complete literal, including
		   unselected members and literals reached through comma operands. */
        if (static_fold && !cc::initializer_static_is_ok(c, x->ty, x->a, &bad))
            return false;
        out->init = x->a;
        *ice = false;
        return x->a != 0;
    }
    case cc::AstNodeCast:
        if (x->aux != cc::AstCastNop && x->aux != cc::AstCastArrayDecay)
            return false;
        return cc::constexpr_subobject(c, x->a, out, ice, static_fold);
    case cc::AstNodeComma: {
        uint32_t bad = 0;

        if (!static_fold || !cc::initializer_static_is_ok(
                                c, cc::node_at(c, x->a)->ty, x->a, &bad))
            return false;
        *ice = false;
        return cc::constexpr_subobject(c, x->b, out, ice, static_fold);
    }
    case cc::AstNodeMember: {
        if (!cc::constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !cc::constexpr_object_unwrap(c, &obj, ice))
            return false;
        if (obj.raw) {
            const cc::Field *f = cc::node_member_field(c, x);

            if (cc::type_at(c, obj.ty)->kind != cc::AstTypeStruct ||
                f->bitfield || (f->off & 7))
                return false;
            *out = obj;
            out->raw_at += f->off / 8;
            out->ty = f->ty;
            return true;
        }
        uint32_t init = obj.init;
        if (!init || cc::node_at(c, init)->op == cc::AstNodeZero)
            return true;
        if (cc::node_at(c, init)->op == cc::AstNodeComplex && x->c < 2) {
            if (x->c) {
                out->init = cc::node_at(c, init)->b;
            } else {
                out->init = cc::node_at(c, init)->a;
            }
            return true;
        }
        if (cc::node_at(c, init)->op != cc::AstNodeInitializer ||
            cc::node_at(c, init)->aux == 1 || x->c >= cc::node_at(c, init)->c ||
            (cc::node_at(c, init)->aux == 2 && cc::node_at(c, init)->a != x->c))
            return false;
        out->init = c->lists[cc::node_at(c, init)->b + x->c];
        return true;
    }
    case cc::AstNodeIndex: {
        cc::Value v{};

        if (!cc::constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !cc::constexpr_object_unwrap(c, &obj, ice) ||
            !cc::constant_eval(c, x->b, &v) || v.kind != cc::CcValueInteger ||
            v.i < 0 ||
            static_cast<U128>(v.i) >=
                static_cast<U128>(cc::type_array_length(c, obj.ty)))
            return false;
        if (obj.raw) {
            cc::AstQualifiedType elem = cc::type_at(c, obj.ty)->base;

            *out = obj;
            out->raw_at += static_cast<uint64_t>(v.i) * cc::type_size(c, elem);
            out->ty = elem;
            return true;
        }
        uint32_t init = obj.init;
        if (!init || cc::node_at(c, init)->op == cc::AstNodeZero)
            return true;
        if (cc::node_at(c, init)->op == cc::AstNodeString) {
            const Cstr *str = &c->strs[cc::node_at(c, init)->a];
            I128 value = 0;

            if (static_cast<U128>(v.i) >= str->n)
                return false;
            for (unsigned k = 0; k < str->esz; k++)
                value |= static_cast<I128>(static_cast<unsigned char>(
                             str->s[static_cast<size_t>(v.i) * str->esz + k]))
                         << (8 * k);
            out->integer = cc::constant_truncate(c, value, x->ty);
            return true;
        }
        if (cc::node_at(c, init)->op != cc::AstNodeInitializer ||
            cc::node_at(c, init)->aux != 1)
            return false;
        const uint32_t *a = &c->lists[cc::node_at(c, init)->b];

        for (uint32_t i = 0; i < cc::node_at(c, init)->c; i++)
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
bool initializer_subobject_find(cc::Unit *unit, uint32_t n, uint32_t *init)
{
    cc::Context *c = cc::context_of(unit);
    cc::ConstexprObject obj{};
    bool ice = true, indexed = false;
    uint32_t root = n;

    if (port::stack_guard_low() ||
        (cc::node_at(c, n)->op != cc::AstNodeMember &&
         cc::node_at(c, n)->op != cc::AstNodeIndex))
        return false;
    while (cc::node_at(c, root)->op == cc::AstNodeMember ||
           cc::node_at(c, root)->op == cc::AstNodeIndex ||
           cc::node_at(c, root)->op == cc::AstNodeCast) {
        indexed |= cc::node_at(c, root)->op == cc::AstNodeIndex;
        root = cc::node_at(c, root)->a;
    }
    /* Clang accepts compound-literal member selection here, but not an
	   indexed array compound literal. C23 constexpr arrays stay separate. */
    if (indexed && cc::node_at(c, root)->op == cc::AstNodeCompoundLiteral)
        return false;
    if (!cc::constexpr_subobject(c, n, &obj, &ice, true) || obj.init == n ||
        obj.raw || (!obj.init && obj.integer))
        return false;
    *init = obj.init;
    return true;
}

static bool constexpr_value(cc::Context *c, uint32_t n, cc::Value *v)
{
    cc::ConstexprObject obj{};
    uint32_t root = n;
    bool ice = true;

    while (cc::node_at(c, root)->op == cc::AstNodeMember ||
           cc::node_at(c, root)->op == cc::AstNodeIndex ||
           cc::node_at(c, root)->op == cc::AstNodeCast)
        root = cc::node_at(c, root)->a;
    uint32_t sym = cc::node_at(c, root)->op == cc::AstNodeVariable
                       ? cc::node_at(c, root)->a
                       : 0;
    for (cc::ConstantEvalGuard *p = cc::constant_eval_path; sym && p;
         p = p->prev)
        if (p->owner == c && p->sym == sym)
            return false;
    cc::ConstantEvalGuard frame = {
        .prev = cc::constant_eval_path, .sym = sym, .owner = c};

    cc::constant_eval_path = &frame;
    bool ok = cc::constexpr_subobject(c, n, &obj, &ice, true) && obj.init != n;
    if (ok) {
        if (obj.raw)
            ok = cc::constexpr_raw_scalar(c, obj, v);
        else if (obj.init)
            ok = cc::constant_eval(c, obj.init, v);
        else {
            memset(v, 0, sizeof *v);
            if (cc::type_is_float(c, obj.ty)) {
                v->kind = cc::CcValueFloat;
            } else {
                v->kind = cc::CcValueInteger;
            }
            v->i = obj.integer;
            ok = cc::type_is_scalar(c, obj.ty);
        }
    }
    cc::constant_eval_path = frame.prev;
    if (ok)
        v->ice = ice && (v->kind == cc::CcValueInteger ||
                         v->kind == cc::CcValueBitint);
    return ok;
}

/* Constant-initializer grammar. Ordinary const variables can be folded as an
   extension elsewhere, but cannot make a constexpr definition valid. */
bool constexpr_initializer_is_ok(cc::Context *c, uint32_t n)
{
    const cc::Node *x = nullptr;
    cc::Value v{};
    cc::ConstexprObject obj{};
    bool ice = true;

    if (!n)
        return true;
    x = cc::node_at(c, n);
    if (cc::node_is_error(c, n))
        return true;
    if (cc::bit_cast_vector_is_constant(c, n))
        return true;
    switch (x->op) {
    case cc::AstNodeNumber:
    case cc::AstNodeBitintNumber:
        return !(x->aux & cc::AstNumberNotConstexpr);
    case cc::AstNodeFloatNumber:
    case cc::AstNodeZero:
    case cc::AstNodeString:
        return true;
    case cc::AstNodeInitializer: {
        const uint32_t *a = &c->lists[x->b];

        for (uint32_t i = 0; i < x->c; i++) {
            if (x->aux == 2 && i != x->a)
                continue;
            uint32_t selected = 0;
            if (x->aux == 1) {
                selected = 3 * i + 2;
            } else {
                selected = i;
            }
            if (!cc::constexpr_initializer_is_ok(c, a[selected]))
                return false;
        }
        return true;
    }
    case cc::AstNodeVariable: {
        for (cc::ConstantEvalGuard *p = cc::constant_eval_path; p; p = p->prev)
            if (p->owner == c && p->sym == x->a)
                return false;
        cc::ConstantEvalGuard frame = {
            .prev = cc::constant_eval_path, .sym = x->a, .owner = c};

        cc::constant_eval_path = &frame;
        bool ok = cc::constexpr_subobject(c, n, &obj, &ice, false) &&
                  obj.init != n && cc::constexpr_initializer_is_ok(c, obj.init);
        cc::constant_eval_path = frame.prev;
        return ok;
    }
    case cc::AstNodeMember:
    case cc::AstNodeIndex:
        if (cc::bit_cast_is_constant(c, n))
            return true;
        return cc::constant_eval(c, n, &v) &&
               cc::constexpr_subobject(c, n, &obj, &ice, false) &&
               obj.init != n && cc::constexpr_initializer_is_ok(c, obj.init);
    case cc::AstNodeCompoundLiteral:
        return cc::constexpr_initializer_is_ok(c, x->a);
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
        if (x->op == cc::AstNodeCast && x->aux == cc::AstCastBitCast)
            return cc::bit_cast_is_constant(c, n);
        return cc::constexpr_initializer_is_ok(c, x->a) &&
               cc::constant_eval(c, n, &v);
    case cc::AstNodeBinary:
        return cc::constexpr_initializer_is_ok(c, x->a) &&
               cc::constexpr_initializer_is_ok(c, x->b) &&
               cc::constant_eval(c, n, &v);
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
        if (!cc::constexpr_initializer_is_ok(c, x->a) ||
            !cc::constant_eval(c, x->a, &v))
            return false;
        if ((v.kind == cc::CcValueInteger &&
             (v.i != 0) == (x->op == cc::AstNodeLogicalOr)) ||
            ((v.kind == cc::CcValueFloat || v.kind == cc::CcValueBitint) &&
             cc::value_is_nonzero(c, &v) == (x->op == cc::AstNodeLogicalOr)))
            return true;
        return cc::constexpr_initializer_is_ok(c, x->b) &&
               cc::constant_eval(c, n, &v);
    case cc::AstNodeConditional:
        if (!cc::constexpr_initializer_is_ok(c, x->a) ||
            !cc::constant_eval(c, x->a, &v))
            return false;
        return cc::constexpr_initializer_is_ok(
                   c,
                   (v.kind == cc::CcValueInteger ? v.i != 0
                                                 : cc::value_is_nonzero(c, &v))
                       ? (x->b ? x->b : x->a)
                       : x->c) &&
               cc::constant_eval(c, n, &v);
    case cc::AstNodeComplex:
        return cc::constexpr_initializer_is_ok(c, x->a) &&
               cc::constexpr_initializer_is_ok(c, x->b);
    case cc::AstNodeBuiltin:
        return cc::constant_eval(c, n, &v) &&
               (v.ice || x->aux == cc::CcBuiltinInf ||
                x->aux == cc::CcBuiltinInff || x->aux == cc::CcBuiltinHugeVal ||
                x->aux == cc::CcBuiltinHugeValf || x->aux == cc::CcBuiltinNan ||
                x->aux == cc::CcBuiltinNanf || x->aux == cc::CcBuiltinNans);
    default:
        return false;
    }
}

static bool constexpr_type_is_variably_modified(cc::Context *c,
                                                cc::AstQualifiedType t)
{
    while (cc::type_is_array(c, t) || cc::type_is_pointer(c, t)) {
        if (cc::type_at(c, t)->flags & cc::AstTypeFlagVla)
            return true;
        t = cc::type_at(c, t)->base;
    }
    return false;
}

/* Constraints apply recursively to array elements and aggregate members, but
   not through pointers: pointer-to-volatile is a valid constexpr null pointer. */
bool constexpr_type_is_valid(cc::Context *c, cc::AstQualifiedType t)
{
    if ((cc::ast_type_qualifiers(t) &
         (cc::AstQualifierVolatile | cc::AstQualifierRestrict)) ||
        (cc::type_at(c, t)->flags & cc::AstTypeFlagAtomic) ||
        cc::constexpr_type_is_variably_modified(c, t))
        return false;
    if (cc::type_is_array(c, t))
        return cc::constexpr_type_is_valid(c, cc::type_at(c, t)->base);
    if (cc::type_is_record(c, t)) {
        const cc::Tag *r = &c->types.tags[cc::type_at(c, t)->aux];

        for (const auto &entry : r->fields_range())
            if (!cc::constexpr_type_is_valid(c, entry.ty))
                return false;
    }
    return true;
}

/* Called before the implicit initialization conversion, so an explicit cast
   remains a deliberate rounding/truncation in the source expression. */
void constexpr_conversion_check(cc::Context *c, uint32_t n,
                                cc::AstQualifiedType to)
{
    cc::AstQualifiedType from = cc::node_at(c, n)->ty;
    cc::Value a{}, b{};
    bool exact = true;

    if (cc::type_is_pointer(c, to)) {
        if (cc::constant_eval(c, n, &a) &&
            (a.kind == cc::CcValueAddress ||
             (a.kind == cc::CcValueInteger && a.i != 0)))
            cc::report_error(c, cc::expression_location(c, n),
                             "constexpr pointer initializer is not null");
        return;
    }
    if (cc::type_is_complex(c, from) && !cc::type_is_complex(c, to)) {
        cc::report_error(c, cc::expression_location(c, n),
                         "constexpr initializer for type '%s' is of type '%s'",
                         cc::tyname(c, to), cc::tyname(c, from));
        return;
    }
    if (!cc::type_is_arithmetic(c, to) || !cc::constant_eval(c, n, &a))
        return;
    if (cc::type_is_integer(c, to) && a.kind == cc::CcValueFloat) {
        cc::report_error(c, cc::expression_location(c, n),
                         "constexpr initializer for type '%s' is of type '%s'",
                         cc::tyname(c, to), cc::tyname(c, from));
        return;
    }
    if (a.kind == cc::CcValueBitint)
        exact = cc::bitint_conversion_is_exact(c, &a, from, to);
    else if (cc::type_is_integer(c, to) && a.kind == cc::CcValueInteger) {
        if (cc::type_is_bitint(c, to)) {
            exact = (cc::type_is_signed(c, to) ||
                     !cc::type_is_signed(c, from) || a.i >= 0);
        } else {
            exact = cc::constant_truncate(c, a.i, to) == a.i;
        }
    } else if (cc::type_is_float(c, to) &&
               (a.kind == cc::CcValueInteger || a.kind == cc::CcValueFloat)) {
        uint32_t converted = cc::conversion_apply(c, n, to);

        if (!cc::constant_eval(c, converted, &b) || b.kind != cc::CcValueFloat)
            return;
        U128 aq = cc::constant_float128_get(&a, cc::type_is_signed(c, from)),
             bq = cc::constant_float128_get(&b, true);

        exact =
            (common::softfloat_is_nan(aq) && common::softfloat_is_nan(bq)) ||
            common::softfloat_compare(aq, bq) == 0;
        if (common::softfloat_is_nan(aq) &&
            !(aq & (static_cast<U128>(1) << 111)) &&
            cc::type_kind(c, from) != cc::type_kind(c, to))
            exact = false;
        if (a.kind == cc::CcValueInteger) {
            U128 magnitude = 0;
            if (cc::type_is_signed(c, from) && a.i < 0) {
                magnitude = static_cast<U128>(0) - static_cast<U128>(a.i);
            } else {
                magnitude = static_cast<U128>(a.i);
            }
            unsigned bits =
                128u - static_cast<unsigned>(
                           cc::count_leading_zeros_128(magnitude, 128));
            unsigned precision =
                cc::type_kind(c, to) == cc::AstTypeFloat16    ? 11
                : cc::type_kind(c, to) == cc::AstTypeBfloat16 ? 8
                : cc::type_kind(c, to) == cc::AstTypeFloat    ? 24
                : cc::type_kind(c, to) == cc::AstTypeDouble
                    ? 53
                    : static_cast<unsigned>(cc::float_precision_bits(c, to)) +
                          1;

            /* Converting back can saturate at an integer endpoint and conceal rounding. */
            if (bits > precision &&
                (magnitude &
                 ((static_cast<U128>(1) << (bits - precision)) - 1)))
                exact = false;
        }
    }
    if (!exact) {
        char value[96];
        char *wide = nullptr;
        if (a.kind == cc::CcValueBitint) {
            wide = cc::bitint_value_format(c, &a, from);
        } else {
            wide = nullptr;
        }

        if (a.kind == cc::CcValueInteger)
            cc::format_i128(value, sizeof value, a.i);
        else
            snprintf(value, sizeof value, "%.9g", a.f);
        cc::report_error(c, cc::expression_location(c, n),
                         "constexpr initializer evaluates to %s which is not "
                         "exactly representable in type '%s'",
                         wide ? wide : value, cc::tyname(c, to));
        free(wide);
    }
}

/* the bytes of a narrow string literal n is (through its conversions) and
   how many, the terminator included; false: n is something else */
static bool string_literal_bytes(cc::Context *c, uint32_t n,
                                 const unsigned char **s, uint32_t *count)
{
    while (cc::node_at(c, n)->op == cc::AstNodeCast)
        n = cc::node_at(c, n)->a;
    if (cc::node_at(c, n)->op != cc::AstNodeString ||
        c->strs[cc::node_at(c, n)->a].esz != 1)
        return false;
    *s = reinterpret_cast<const unsigned char *>(
        c->strs[cc::node_at(c, n)->a].s);
    *count = c->strs[cc::node_at(c, n)->a].n;
    return true;
}

/*
 * A call of a C library function that clang folds as the builtin it is: the
 * fold table's row for __builtin_NAME (frontend/builtin-fold.h) says whether
 * the C front end evaluates it and which operation it is.  Only a call of
 * the library's own extern function counts, as the declared one is not
 * known to be the library's.
 */
static bool library_call_fold(cc::Context *c, const cc::Node *x, cc::Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    uint32_t f = x->a;
    std::array<char, 64> spelling;
    const VfoldRow *row = nullptr;
    cc::Value a{};
    const char *nm = nullptr;
    int l = 0;

    while (cc::node_at(c, f)->op == cc::AstNodeCast ||
           cc::node_at(c, f)->op == cc::AstNodeAddress)
        f = cc::node_at(c, f)->a;
    if (cc::node_at(c, f)->op != cc::AstNodeVariable ||
        (c->syms[cc::node_at(c, f)->a].kind != cc::AstSymbolFunction &&
         c->syms[cc::node_at(c, f)->a].kind != cc::AstSymbolBuiltin) ||
        c->syms[cc::node_at(c, f)->a].sc == cc::AstStorageStatic)
        return false;
    if (c->syms[cc::node_at(c, f)->a].kind == cc::AstSymbolBuiltin) {
        nm = cc::builtin_table_get()[c->syms[cc::node_at(c, f)->a].val].name;
        l = static_cast<int>(strlen(nm));
    } else {
        nm = cc::identifier_name(c->syms[cc::node_at(c, f)->a].name, &l);
    }
    if (l < 2 || l > 40)
        return false;
    if (l > 10 && !memcmp(nm, "__builtin_", 10)) {
        row = vfold_find(nm,
                         static_cast<size_t>(l)); /* the builtin's own symbol */
    } else {
        memcpy(spelling.data(), "__builtin_", 10);
        memcpy(spelling.data() + 10, nm, static_cast<size_t>(l));
        row = vfold_find(spelling.data(), static_cast<size_t>(l) + 10);
    }
    if (!vfold_in_language(row, 0))
        return false;
    switch (row->op) {
    case VfoldStrlen: {
        uint32_t s = 0;

        if (x->c != 1)
            return false;
        s = arg[0];
        while (cc::node_at(c, s)->op == cc::AstNodeCast)
            s = cc::node_at(c, s)->a;
        if (cc::node_at(c, s)->op != cc::AstNodeString ||
            c->strs[cc::node_at(c, s)->a].esz != 1)
            return false;
        v->kind = cc::CcValueInteger;
        v->ice = false;
        v->i = static_cast<I128>(strlen(c->strs[cc::node_at(c, s)->a].s));
        return true;
    }
    case VfoldStrcmp:
    case VfoldStrncmp:
    case VfoldMemcmp: {
        const unsigned char *p = nullptr, *q = nullptr;
        uint32_t np = 0, nq = 0;
        U128 limit = ~static_cast<U128>(0);
        bool ice = true;

        if (x->c != 2 + (row->op != VfoldStrcmp) ||
            !cc::string_literal_bytes(c, arg[0], &p, &np) ||
            !cc::string_literal_bytes(c, arg[1], &q, &nq))
            return false;
        if (row->op != VfoldStrcmp) {
            if (!cc::constant_eval(c, arg[2], &a) ||
                a.kind != cc::CcValueInteger)
                return false;
            limit = static_cast<U128>(a.i);
            ice = a.ice;
        }
        v->kind = cc::CcValueInteger;
        v->ice = ice;
        v->i = 0;
        for (U128 wide = 0; wide < limit; wide++) {
            const auto i = static_cast<size_t>(wide);
            if (wide >= np || wide >= nq)
                return false; /* reads past an array: not a constant */
            if (p[i] != q[i]) {
                v->i = -1;
                if (p[i] > q[i])
                    v->i = 1;
                return true;
            }
            if (!p[i] && row->op != VfoldMemcmp)
                break;
        }
        return true;
    }
    case VfoldAbsolute: {
        U128 magnitude = 0;

        if (x->c != 1 || !cc::constant_eval(c, arg[0], &a) ||
            a.kind != cc::CcValueInteger ||
            !vfold_integer(VfoldAbsolute, static_cast<U128>(a.i),
                           static_cast<unsigned>(
                               cc::type_size(c, cc::node_at(c, arg[0])->ty)) *
                               8,
                           &magnitude))
            return false;
        v->kind = cc::CcValueInteger;
        v->ice = a.ice;
        v->i = cc::constant_truncate(c, static_cast<I128>(magnitude), x->ty);
        return true;
    }
    default:
        return false;
    }
}

bool constant_eval(cc::Context *c, uint32_t n, cc::Value *v)
{
    const cc::Node *x = cc::node_at(c, n);
    cc::Value a{}, b{};

    memset(v, 0, sizeof(*v));
    if (x->op == cc::AstNodeBitintNumber ||
        ((x->op == cc::AstNodeCast || x->op == cc::AstNodeUnary) &&
         (cc::type_is_bitint(c, x->ty) ||
          cc::type_is_bitint(c, cc::node_at(c, x->a)->ty))) ||
        (x->op == cc::AstNodeBinary &&
         (cc::type_is_bitint(c, cc::node_at(c, x->a)->ty) ||
          cc::type_is_bitint(c, cc::node_at(c, x->b)->ty))))
        return cc::bitint_read_eval(c, n, v);
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
    /* the parser's stack check bounds the nesting (cc_cast_expression_parse); ASan's frames make
	   this recursion's larger than the parser's (vcc-stress ternary-100k) */
    if (port::stack_guard_low())
        return false;
#endif
#endif
    switch (x->op) {
    case cc::AstNodeNumber:
        v->kind = cc::CcValueInteger;
        v->i = c->ipool[x->a];
        v->ice = !(x->aux & cc::AstNumberNotIce);
        return true;
    case cc::AstNodeFloatNumber:
        v->kind = cc::CcValueFloat;
        v->f = c->fpool[x->a];
        if (cc::type_is_float128(c, x->ty))
            v->q = cc::float_pool_float128(c, x->a), v->ld = true;
        v->ice = true; /* only as the operand of a cast; arithmetic clears it */
        return true;
    case cc::AstNodeZero: {
        if (cc::type_is_float(c, x->ty)) {
            v->kind = cc::CcValueFloat;
        } else {
            v->kind = cc::CcValueInteger;
        }
    }
        v->ice = true;
        return cc::type_is_scalar(c, x->ty);
    case cc::AstNodeMember:
        return cc::constexpr_value(c, n, v) || cc::bit_cast_value(c, n, v);
    case cc::AstNodeVariable: {
        /* a const integer variable with a constant initializer folds (not an ICE) */
        const cc::Sym *s = &c->syms[x->a];

        if (s->kind == cc::AstSymbolVariable &&
            (cc::ast_type_qualifiers(s->ty) &
             (cc::AstQualifierConst | cc::AstQualifierVolatile)) ==
                cc::AstQualifierConst &&
            (cc::type_is_integer(c, s->ty) ||
             (s->flags & cc::AstSymbolFlagConstexpr)) &&
            s->body && !(s->flags & cc::AstSymbolFlagInvalid)) {
            for (cc::ConstantEvalGuard *p = cc::constant_eval_path; p;
                 p = p->prev)
                if (p->owner == c && p->sym == x->a)
                    return false;
            cc::ConstantEvalGuard frame = {
                .prev = cc::constant_eval_path, .sym = x->a, .owner = c};

            cc::constant_eval_path = &frame;
            bool ok = cc::constant_eval(c, s->body, v) &&
                      (v->kind == cc::CcValueInteger ||
                       v->kind == cc::CcValueBitint ||
                       (s->flags & cc::AstSymbolFlagConstexpr));
            cc::constant_eval_path = frame.prev;
            if (ok) {
                v->ice = (s->flags & cc::AstSymbolFlagConstexpr) &&
                         (v->kind == cc::CcValueInteger ||
                          v->kind == cc::CcValueBitint);
                return true;
            }
        }
        return false;
    }
    case cc::AstNodeCast: {
        cc::AstQualifiedType to = x->ty;

        switch (x->aux) {
        case cc::AstCastArrayDecay:
        case cc::AstCastFunctionDecay:
            return cc::constant_eval_address(c, x->a, v);
        case cc::AstCastVoid:
            return false;
        case cc::AstCastNullPointer:
            v->kind = cc::CcValueInteger;
            v->ice = cc::constant_eval(c, x->a, &a) && a.ice;
            return true;
        case cc::AstCastBitCast:
            return cc::bit_cast_value(c, n, v);
        case cc::AstCastUnion:
        case cc::AstCastSplat:
            return false;
        }
        if (!cc::constant_eval(c, x->a, &a))
            return false;
        *v = a;
        switch (x->aux) {
        case cc::AstCastNop:
            if (a.kind == cc::CcValueInteger && !cc::type_is_pointer(c, to))
                v->i = cc::constant_truncate(c, a.i, to);
            return true;
        case cc::AstCastInteger:
            if (a.kind == cc::CcValueAddress && a.sublabel &&
                cc::type_size(c, to) >= 4)
                return true; /* a label difference, as a 4- or 8-byte word */
            if (a.kind != cc::CcValueInteger)
                return false;
            v->i = cc::constant_truncate(c, a.i, to);
            return true;
        case cc::AstCastBool:
            v->kind = cc::CcValueInteger;
            if (a.kind == cc::CcValueInteger)
                v->i = a.i != 0;
            else if (a.kind == cc::CcValueFloat)
                v->i = cc::value_is_nonzero(c, &a),
                v->ice = cc::constant_is_float_literal(c, x->a);
            else if (cc::value_is_weak(c, &a))
                return false;
            else
                v->i = 1,
                v->ice = false; /* address of an object is never null */
            v->sym = v->str = v->label = 0;
            return true;
        case cc::AstCastIntegerToFloat:
            if (a.kind != cc::CcValueInteger)
                return false;
            v->kind = cc::CcValueFloat;
            v->ice = false;
            if (cc::type_is_float128(c, to)) {
                cc::constant_float128_set(
                    v, common::softfloat_of_integer_with_precision(
                           a.i, cc::type_is_signed(c, cc::node_at(c, x->a)->ty),
                           cc::float_precision_bits(c, to)));
                return true;
            }
            if (cc::type_is_signed(c, cc::node_at(c, x->a)->ty)) {
                v->f = static_cast<double>(a.i);
            } else {
                v->f = static_cast<double>(static_cast<U128>(a.i));
            }
            if (cc::type_kind(c, to) == cc::AstTypeBfloat16)
                v->f = common::bf_to_d(
                    common::softfloat_to_bfloat16(common::softfloat_of_integer(
                        a.i, cc::type_is_signed(c, cc::node_at(c, x->a)->ty))));
            else if (cc::type_kind(c, to) == cc::AstTypeFloat16)
                v->f = common::h_to_d(
                    common::softfloat_to_half(common::softfloat_of_integer(
                        a.i, cc::type_is_signed(c, cc::node_at(c, x->a)->ty))));
            else if (cc::type_kind(c, to) == cc::AstTypeFloat) {
                if (cc::type_is_signed(c, cc::node_at(c, x->a)->ty)) {
                    v->f = static_cast<double>(static_cast<float>(a.i));
                } else {
                    v->f = static_cast<double>(
                        static_cast<float>(static_cast<U128>(a.i)));
                }
            } /* one rounding */
            return true;
        case cc::AstCastFloatToInteger:
            if (a.kind != cc::CcValueFloat)
                return false;
            v->kind = cc::CcValueInteger;
            v->i = cc::constant_truncate(
                c,
                common::softfloat_to_integer_saturating(
                    cc::constant_float128_get(&a, true),
                    static_cast<int>(cc::type_integer_bits(c, to)),
                    cc::type_is_signed(c, to)),
                to);
            v->ld = false;
            v->ice = cc::constant_is_float_literal(c, x->a);
            return true;
        case cc::AstCastFloatToFloat:
            if (a.kind != cc::CcValueFloat)
                return false;
            if (a.ld && common::softfloat_is_nan(a.q))
                a.q |= static_cast<U128>(1) << 111;
            v->ice = false;
            if (cc::type_is_float128(c, to))
                cc::constant_float128_set(
                    v, common::softfloat_to_precision(
                           cc::constant_float128_get(&a, true),
                           cc::float_precision_bits(c, to)));
            else if (cc::type_kind(c, to) == cc::AstTypeBfloat16)
                v->f = common::bf_to_d(common::softfloat_to_bfloat16(
                    cc::constant_float128_get(&a, true))),
                v->ld = false;
            else if (cc::type_kind(c, to) == cc::AstTypeFloat16)
                v->f = common::h_to_d(common::softfloat_to_half(
                    cc::constant_float128_get(&a, true))),
                v->ld = false;
            else if (a.ld && cc::type_kind(c, to) == cc::AstTypeFloat)
                v->f = common::softfloat_to_float(a.q),
                v->ld = false; /* one rounding */
            else if (cc::type_kind(c, to) == cc::AstTypeFloat)
                v->f = static_cast<float>(a.f);
            else
                v->ld = false; /* f already holds the nearest double */
            return true;
        case cc::AstCastPointerToInteger:
            v->ice = false;
            if (a.kind == cc::CcValueInteger)
                v->i = cc::constant_truncate(c, a.i, to);
            else if (!holds_address(c, to))
                return false;
            return true;
        case cc::AstCastIntegerToPointer:
            if (a.kind == cc::CcValueInteger)
                v->i = static_cast<I128>(static_cast<uint64_t>(a.i));
            /* (void *)ICE stays an ICE for null pointer constant purposes */
            return true;
        case cc::AstCastPointerToPointer:
            return true;
        }
        return false;
    }
    case cc::AstNodeUnary:
        if (!cc::constant_eval(c, x->a, &a))
            return false;
        *v = a;
        if (a.kind == cc::CcValueFloat) {
            v->ice = false;
            if (x->aux == lex::LexTokenMinus)
                v->f = -a.f, v->q = a.q ^ Q_SIGN;
            else if (x->aux == lex::LexTokenExclamation)
                v->kind = cc::CcValueInteger,
                v->i = !cc::value_is_nonzero(c, &a), v->ld = false;
            return true;
        }
        if (a.kind == cc::CcValueAddress) {
            if (x->aux == lex::LexTokenExclamation &&
                !cc::value_is_weak(c, &a)) {
                v->kind = cc::CcValueInteger, v->i = 0, v->ice = false,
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
            v->i = cc::constant_truncate(
                c,
                common::integer_operate(
                    operation, cc::constant_integer_type(c, x->ty), a.i, 0)
                    .value,
                x->ty);
            break;
        }
        case lex::LexTokenExclamation:
            v->i = a.i == 0;
            break;
        }
        return true;
    case cc::AstNodeCompoundLiteral: /* (T){ v } of scalar type: its value */
        if (!cc::type_is_scalar(c, x->ty) || !x->a)
            return false;
        if (cc::node_at(c, x->a)->op == cc::AstNodeInitializer)
            return false;
        if (!cc::constant_eval(c, x->a, v))
            return false;
        v->ice = false;
        return true;
    case cc::
        AstNodeCall: /* abs(-3), strlen("literal"): clang folds the library builtin */
        return cc::library_call_fold(c, x, v);
    case cc::AstNodeBinary: {
        int op = x->aux;
        cc::AstQualifiedType lt = cc::node_at(c, x->a)->ty, rt = 0;

        if (!cc::constant_eval(c, x->a, &a) || !cc::constant_eval(c, x->b, &b))
            return false;
        rt = cc::node_at(c, x->b)->ty;
        v->kind = cc::CcValueInteger;
        v->ice = a.ice && b.ice;
        /* pointer arithmetic and comparisons */
        if (cc::type_is_pointer(c, lt) || cc::type_is_pointer(c, rt) ||
            a.kind == cc::CcValueAddress || b.kind == cc::CcValueAddress) {
            v->ice = false;
            if (cc::type_is_pointer(c, x->ty)) { /* ptr +- int */
                const cc::Value *pv = cc::type_is_pointer(c, lt) ? &a : &b,
                                *iv = cc::type_is_pointer(c, lt) ? &b : &a;
                uint64_t es = cc::pointer_element_size(
                    c, cc::type_is_pointer(c, lt) ? lt : rt);

                if (iv->kind != cc::CcValueInteger)
                    return false;
                *v = *pv;
                v->ice = false;
                v->i += (op == lex::LexTokenMinus ? -iv->i : iv->i) *
                        static_cast<I128>(es);
                return true;
            }
            if (op == lex::LexTokenMinus && cc::type_is_pointer(c, lt) &&
                cc::type_is_pointer(c, rt) && a.kind == cc::CcValueAddress &&
                b.kind == cc::CcValueAddress && a.label && b.label &&
                a.label != b.label && !a.sublabel && !b.sublabel) {
                /* &&l1 - &&l0 */
                *v = a;
                v->ice = false;
                v->sublabel = b.label;
                v->i = a.i - b.i;
                return true;
            }
            if (op == lex::LexTokenMinus && cc::type_is_pointer(c, lt) &&
                cc::type_is_pointer(c, rt)) {
                if (a.kind != b.kind || a.sym != b.sym || a.str != b.str ||
                    a.label != b.label)
                    return false;
                v->i = (a.i - b.i) /
                       static_cast<I128>(cc::pointer_element_size(c, lt));
                return true;
            }
            /* an address cast to an integer of its size, plus or minus an integer: a relocation */
            if ((op == lex::LexTokenPlus || op == lex::LexTokenMinus) &&
                cc::type_size(c, x->ty) == cc::pointer_size(c) &&
                ((a.kind == cc::CcValueAddress &&
                  b.kind == cc::CcValueInteger) ||
                 (op == lex::LexTokenPlus && a.kind == cc::CcValueInteger &&
                  b.kind == cc::CcValueAddress))) {
                const cc::Value *pv = a.kind == cc::CcValueAddress ? &a : &b,
                                *iv = a.kind == cc::CcValueAddress ? &b : &a;
                I128 d = 0;
                if (op == lex::LexTokenMinus) {
                    d = -iv->i;
                } else {
                    d = iv->i;
                }

                *v = *pv;
                v->ice = false;
                v->i += d;
                return true;
            }
            /* comparison */
            if (a.kind == cc::CcValueAddress || b.kind == cc::CcValueAddress) {
                bool same = a.kind == b.kind && a.sym == b.sym &&
                            a.str == b.str && a.label == b.label;

                if (!same) {
                    /* &obj vs null */
                    if (((a.kind == cc::CcValueInteger && a.i == 0) ||
                         (b.kind == cc::CcValueInteger && b.i == 0)) &&
                        !cc::value_is_weak(c, &a) &&
                        !cc::value_is_weak(c, &b)) {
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
                if (a.kind == cc::CcValueInteger &&
                    b.kind == cc::CcValueInteger)
                    break; /* integers cast from pointers */
                return false;
            default:
                return false;
            }
        }
        if (a.kind == cc::CcValueFloat || b.kind == cc::CcValueFloat) {
            v->ice = false;
            return cc::constant_float_binary(c, x, &a, &b, v);
        }
        return cc::constant_integer_binary(c, x, a.i, b.i, v);
    }
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr: {
        bool t = false;

        if (!cc::constant_eval(c, x->a, &a))
            return false;
        if (cc::value_is_weak(c, &a))
            return false;
        if (a.kind == cc::CcValueInteger) {
            t = a.i != 0;
        } else if (a.kind == cc::CcValueFloat || a.kind == cc::CcValueBitint) {
            t = cc::value_is_nonzero(c, &a);
        } else {
            t = true;
        }
        v->kind = cc::CcValueInteger;
        if (a.kind == cc::CcValueAddress)
            a.ice = false;
        if ((x->op == cc::AstNodeLogicalAnd && !t) ||
            (x->op == cc::AstNodeLogicalOr && t)) {
            v->i = x->op == cc::AstNodeLogicalOr;
            v->ice = a.ice;
            return true;
        }
        if (!cc::constant_eval(c, x->b, &b) || cc::value_is_weak(c, &b))
            return false;
        if (b.kind == cc::CcValueInteger) {
            v->i = static_cast<I128>(b.i != 0);
        } else if (b.kind == cc::CcValueFloat || b.kind == cc::CcValueBitint) {
            v->i = static_cast<I128>(cc::value_is_nonzero(c, &b));
        } else {
            v->i = 1;
        }
        v->ice = a.ice && b.ice && b.kind != cc::CcValueAddress;
        return true;
    }
    case cc::AstNodeConditional: {
        bool t = false, ice = false;

        if (!cc::constant_eval(c, x->a, &a))
            return false;
        if (cc::value_is_weak(c, &a))
            return false;
        if (a.kind == cc::CcValueInteger) {
            t = a.i != 0;
        } else if (a.kind == cc::CcValueFloat || a.kind == cc::CcValueBitint) {
            t = cc::value_is_nonzero(c, &a);
        } else {
            t = true;
        }
        ice = a.ice && a.kind != cc::CcValueAddress;
        if (!x->b) { /* a ?: c */
            if (t) {
                *v = a;
                return true;
            }
            if (!cc::constant_eval(c, x->c, v))
                return false;
            v->ice = v->ice && ice;
            return true;
        }
        uint32_t selected = 0;
        if (t) {
            selected = x->b;
        } else {
            selected = x->c;
        }
        if (!cc::constant_eval(c, selected, v))
            return false;
        v->ice = v->ice && ice;
        return true;
    }
    case cc::AstNodeComma:
        if (!cc::constant_eval(c, x->b, v))
            return false;
        v->ice = false;
        return true;
    case cc::AstNodeAddress:
        if (cc::node_at(c, x->a)->op == cc::AstNodeLabelAddress)
            return cc::constant_eval(c, x->a, v);
        return cc::constant_eval_address(c, x->a, v);
    case cc::AstNodeLabelAddress:
        v->kind = cc::CcValueAddress;
        v->label = x->a + 1;
        return true;
    case cc::AstNodeIndex:
    case cc::AstNodeDereference: {
        if (x->op == cc::AstNodeIndex &&
            (cc::constexpr_value(c, n, v) || cc::bit_cast_value(c, n, v)))
            return true;
        /* "abc"[1], *"abc": an element of a string literal folds (clang) */
        const Cstr *st = nullptr;
        size_t sz = 0;
        if (cc::type_is_integer(c, x->ty)) {
            sz = cc::type_size(c, x->ty);
        } else {
            sz = 0;
        }
        int64_t e = 0;

        if (!sz || !cc::constant_eval_address(c, n, &a) ||
            a.kind != cc::CcValueAddress || !a.str || a.sym || a.label ||
            a.sublabel)
            return false;
        st = &c->strs[a.str - 1];
        if (sz != st->esz || a.i < 0 || a.i % static_cast<I128>(sz) ||
            a.i / static_cast<I128>(sz) >= st->n)
            return false;
        e = 0;
        for (size_t k = 0; k < sz; k++) /* little endian */
            e |= static_cast<int64_t>(
                     static_cast<uint8_t>(st->s[static_cast<size_t>(a.i) + k]))
                 << (8 * k);
        if (cc::type_is_signed(c, x->ty) && sz < 8)
            e = static_cast<int64_t>(static_cast<uint64_t>(e)
                                     << (64 - 8 * sz)) >>
                (64 - 8 * sz);
        v->kind = cc::CcValueInteger;
        v->i = e;
        v->ice = false;
        return true;
    }
    case cc::AstNodeBuiltin:
        return cc::builtin_fold(c, x, v);
    default:
        return false;
    }
}

/* is n a null pointer constant (C11 6.3.2.3p3, clang: ICE or (void *)ICE) */
bool expression_is_null_pointer_constant(cc::Context *c, uint32_t n)
{
    const cc::Node *x = cc::node_at(c, n);
    cc::Value v{};

    if (cc::type_is_integer(c, x->ty))
        return cc::constant_eval(c, n, &v) && v.kind == cc::CcValueInteger &&
               v.ice && v.i == 0;
    if (cc::type_is_pointer(c, x->ty) && x->op == cc::AstNodeCast &&
        (x->aux == cc::AstCastIntegerToPointer ||
         x->aux == cc::AstCastNullPointer ||
         x->aux == cc::AstCastPointerToPointer)) {
        cc::AstQualifiedType pt = cc::type_at(c, x->ty)->base;

        if (cc::type_kind(c, pt) != cc::AstTypeVoid ||
            cc::ast_type_qualifiers(pt))
            return false;
        if (x->aux == cc::AstCastPointerToPointer)
            return cc::expression_is_null_pointer_constant(c, x->a);
        return cc::constant_eval(c, n, &v) && v.kind == cc::CcValueInteger &&
               v.ice && v.i == 0;
    }
    return false;
}

/* int value of a constant expression (array sizes, widths, cases, enums) */
bool constant_integer(cc::Context *c, uint32_t n, I128 *out)
{
    cc::Value v{};

    if (!cc::constant_eval(c, n, &v) || v.kind != cc::CcValueInteger)
        return false;
    *out = v.i;
    return true;
}

} // namespace cc

} // extern "C++"
