/* vcc front end: constant evaluation (integer constant expressions and foldable ones, as clang) */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"
#include "frontend/builtin-fold.h"
#include "common/span.h"

namespace cc
{

CC_PRIVATE I128 constant_truncate(cc::Context *c, I128 v,
                                  cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);
    unsigned bits;

    if (k == cc::AstTypeBool)
        return v != 0;
    if (k == cc::AstTypePointer)
        return static_cast<I128>(static_cast<uint64_t>(v));
    bits = cc::type_integer_bits(c, t);
    if (bits >= 128) {
        if (cc::type_is_signed(c, t)) {
            return v;
        } else {
            return static_cast<I128>(static_cast<U128>(v));
        }
    }
    {
        U128 m = (static_cast<U128>(1) << bits) - 1;
        U128 x = static_cast<U128>(v) & m;

        if (cc::type_is_signed(c, t) && (x >> (bits - 1)) & 1)
            return static_cast<I128>(x | ~m);
        return static_cast<I128>(x);
    }
}

/* the size pointer arithmetic on `ptr` steps by: 1 for void and function pointers (GNU) */
CC_PRIVATE uint64_t pointer_element_size(cc::Context *c,
                                         cc::AstQualifiedType ptr)
{
    cc::AstQualifiedType b = AST_TYPE(c, ptr)->base;
    int k = AST_TYPE_KIND(c, b);

    if (k == cc::AstTypeVoid || k == cc::AstTypeFunction)
        return 1;
    return cc::type_size(c, b);
}

static bool constant_eval_address(cc::Context *c, uint32_t n, cc::Value *v);

CC_PRIVATE const cc::Field *node_member_field(cc::Context *c, const cc::Node *x)
{
    return &c->tags[x->b].f[x->c];
}

static bool constant_eval_address(cc::Context *c, uint32_t n, cc::Value *v)
{
    const cc::Node *x = AST_NODE(n);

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
        cc::Value b;

        if (!cc::constant_eval(c, x->a, v) || !cc::constant_eval(c, x->b, &b) ||
            b.kind != cc::CcValueInteger)
            return false;
        if (v->kind != cc::CcValueAddress && v->kind != cc::CcValueInteger)
            return false;
        v->i += b.i * static_cast<I128>(
                          cc::pointer_element_size(c, AST_NODE(x->a)->ty));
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
    while (AST_NODE(n)->op == cc::AstNodeCast &&
           AST_NODE(n)->aux == cc::AstCastNop)
        n = AST_NODE(n)->a;
    return AST_NODE(n)->op == cc::AstNodeFloatNumber;
}

/* binary128 folding: a value is exact at that precision (ld) or a double or an integer */
static void constant_float128_set(cc::Value *v, U128 q)
{
    v->kind = cc::CcValueFloat;
    v->ld = true;
    v->q = q;
    v->f = common::softfloat_to_double(q);
}
static U128 constant_float128_get(const cc::Value *v, bool sgn)
{
    if (v->kind == cc::CcValueInteger) {
        return common::softfloat_of_integer(v->i, sgn);
    } else if (v->ld) {
        return v->q;
    } else {
        return common::softfloat_of_double(v->f);
    }
}
/* nonzero, as a condition */
static bool value_is_nonzero(cc::Context *c, const cc::Value *v)
{
    if (v->kind == cc::CcValueBitint) {
        return cc::bitint_value_is_nonzero(c, v);
    } else if (v->ld) {
        return common::softfloat_is_nonzero(v->q);
    } else {
        return v->f != 0;
    }
}
/* an address that may be null: a weak symbol's (clang: Decl::isWeak) */
static bool value_is_weak(const cc::Context *c, const cc::Value *v)
{
    return v->kind == cc::CcValueAddress && v->sym &&
           (c->syms[v->sym].flags & cc::AstSymbolFlagWeak);
}

CC_PRIVATE int count_leading_zeros_128(U128 x, unsigned bits)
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
static _Thread_local cc::ConstantEvalGuard *constant_eval_path;

/* Aggregate copies keep a reference to the source object in the AST. Follow
   only certified constant objects, with the same cycle guard as evaluation. */
static bool constexpr_unwrap(cc::Context *c, uint32_t n, uint32_t *out,
                             bool *ice)
{
    const cc::Node *x = AST_NODE(n);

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
};

static bool constexpr_object_unwrap(cc::Context *c, cc::ConstexprObject *obj,
                                    bool *ice)
{
    if (!obj->init)
        return true;
    if (!cc::constexpr_unwrap(c, obj->init, &obj->init, ice))
        return false;
    obj->ty = AST_NODE(obj->init)->ty;
    return true;
}

/* Resolve a constant aggregate subobject to the initializer which supplies it.
   Identity matters: a const object is not a C23 constexpr object. */
static bool constexpr_subobject(cc::Context *c, uint32_t n,
                                cc::ConstexprObject *out, bool *ice,
                                bool static_fold)
{
    const cc::Node *x = AST_NODE(n);
    cc::ConstexprObject obj;

    *out = VCC_LITERAL(cc::ConstexprObject, .ty = x->ty);
    switch (x->op) {
    case cc::AstNodeVariable: {
        const cc::Sym *s = &c->syms[x->a];

        if (!s->body || (s->flags & cc::AstSymbolFlagInvalid) ||
            s->kind != cc::AstSymbolVariable)
            return false;
        if (!(s->flags & cc::AstSymbolFlagConstexpr)) {
            /* clang, static data only: a read of a const, non-volatile object with an
			   initializer (clk_main[0], ca[1].index), not an ICE (int e[ci[0]] is a
			   folded VLA), not for a constexpr definition (cc_constexpr_initializer_is_ok) */
            cc::AstQualifiedType t = s->ty;
            unsigned q = AST_QUALIFIED_TYPE_QUALIFIERS(t);

            while (cc::type_is_array(c, t))
                t = AST_TYPE(c, t)->base, q |= AST_QUALIFIED_TYPE_QUALIFIERS(t);
            if (!static_fold ||
                (q & (cc::AstQualifierConst | cc::AstQualifierVolatile)) !=
                    cc::AstQualifierConst)
                return false;
            *ice = false;
        }
        out->init = s->body;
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

        if (!static_fold ||
            !cc::initializer_static_is_ok(c, AST_NODE(x->a)->ty, x->a, &bad))
            return false;
        *ice = false;
        return cc::constexpr_subobject(c, x->b, out, ice, static_fold);
    }
    case cc::AstNodeMember: {
        if (!cc::constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !cc::constexpr_object_unwrap(c, &obj, ice))
            return false;
        uint32_t init = obj.init;
        if (!init || AST_NODE(init)->op == cc::AstNodeZero)
            return true;
        if (AST_NODE(init)->op == cc::AstNodeComplex && x->c < 2) {
            if (x->c) {
                out->init = AST_NODE(init)->b;
            } else {
                out->init = AST_NODE(init)->a;
            }
            return true;
        }
        if (AST_NODE(init)->op != cc::AstNodeInitializer ||
            AST_NODE(init)->aux == 1 || x->c >= AST_NODE(init)->c ||
            (AST_NODE(init)->aux == 2 && AST_NODE(init)->a != x->c))
            return false;
        out->init = c->lists[AST_NODE(init)->b + x->c];
        return true;
    }
    case cc::AstNodeIndex: {
        cc::Value v;

        if (!cc::constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !cc::constexpr_object_unwrap(c, &obj, ice) ||
            !cc::constant_eval(c, x->b, &v) || v.kind != cc::CcValueInteger ||
            v.i < 0 ||
            static_cast<U128>(v.i) >=
                static_cast<U128>(cc::type_array_length(c, obj.ty)))
            return false;
        uint32_t init = obj.init;
        if (!init || AST_NODE(init)->op == cc::AstNodeZero)
            return true;
        if (AST_NODE(init)->op == cc::AstNodeString) {
            const Cstr *str = &c->strs[AST_NODE(init)->a];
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
        if (AST_NODE(init)->op != cc::AstNodeInitializer ||
            AST_NODE(init)->aux != 1)
            return false;
        const uint32_t *a = &c->lists[AST_NODE(init)->b];

        for (uint32_t i = 0; i < AST_NODE(init)->c; i++)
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
bool initializer_subobject_find(cc::Context *c, uint32_t n, uint32_t *init)
{
    cc::ConstexprObject obj;
    bool ice = true, indexed = false;
    uint32_t root = n;

    if (port::stack_guard_low() || (AST_NODE(n)->op != cc::AstNodeMember &&
                                    AST_NODE(n)->op != cc::AstNodeIndex))
        return false;
    while (AST_NODE(root)->op == cc::AstNodeMember ||
           AST_NODE(root)->op == cc::AstNodeIndex ||
           AST_NODE(root)->op == cc::AstNodeCast) {
        indexed |= AST_NODE(root)->op == cc::AstNodeIndex;
        root = AST_NODE(root)->a;
    }
    /* Clang accepts compound-literal member selection here, but not an
	   indexed array compound literal. C23 constexpr arrays stay separate. */
    if (indexed && AST_NODE(root)->op == cc::AstNodeCompoundLiteral)
        return false;
    if (!cc::constexpr_subobject(c, n, &obj, &ice, true) || obj.init == n ||
        (!obj.init && obj.integer))
        return false;
    *init = obj.init;
    return true;
}

static bool constexpr_value(cc::Context *c, uint32_t n, cc::Value *v)
{
    cc::ConstexprObject obj;
    uint32_t root = n;
    bool ice = true;

    while (AST_NODE(root)->op == cc::AstNodeMember ||
           AST_NODE(root)->op == cc::AstNodeIndex ||
           AST_NODE(root)->op == cc::AstNodeCast)
        root = AST_NODE(root)->a;
    uint32_t sym =
        AST_NODE(root)->op == cc::AstNodeVariable ? AST_NODE(root)->a : 0;
    for (cc::ConstantEvalGuard *p = cc::constant_eval_path; sym && p;
         p = p->prev)
        if (p->owner == c && p->sym == sym)
            return false;
    cc::ConstantEvalGuard frame = {
        .prev = cc::constant_eval_path, .sym = sym, .owner = c};

    cc::constant_eval_path = &frame;
    bool ok = cc::constexpr_subobject(c, n, &obj, &ice, true) && obj.init != n;
    if (ok) {
        if (obj.init)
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
CC_PRIVATE bool constexpr_initializer_is_ok(cc::Context *c, uint32_t n)
{
    const cc::Node *x;
    cc::Value v;
    cc::ConstexprObject obj;
    bool ice = true;

    if (!n)
        return true;
    x = AST_NODE(n);
    if (AST_NODE_IS_ERROR(n))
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
            uint32_t selected;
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
        if (AST_TYPE(c, t)->flags & cc::AstTypeFlagVla)
            return true;
        t = AST_TYPE(c, t)->base;
    }
    return false;
}

/* Constraints apply recursively to array elements and aggregate members, but
   not through pointers: pointer-to-volatile is a valid constexpr null pointer. */
CC_PRIVATE bool constexpr_type_is_valid(cc::Context *c, cc::AstQualifiedType t)
{
    if ((AST_QUALIFIED_TYPE_QUALIFIERS(t) &
         (cc::AstQualifierVolatile | cc::AstQualifierRestrict)) ||
        (AST_TYPE(c, t)->flags & cc::AstTypeFlagAtomic) ||
        cc::constexpr_type_is_variably_modified(c, t))
        return false;
    if (cc::type_is_array(c, t))
        return cc::constexpr_type_is_valid(c, AST_TYPE(c, t)->base);
    if (cc::type_is_record(c, t)) {
        const cc::Tag *r = &c->tags[AST_TYPE(c, t)->aux];

        for (const auto &entry : r->fields_range())
            if (!cc::constexpr_type_is_valid(c, entry.ty))
                return false;
    }
    return true;
}

/* Called before the implicit initialization conversion, so an explicit cast
   remains a deliberate rounding/truncation in the source expression. */
CC_PRIVATE void constexpr_conversion_check(cc::Context *c, uint32_t n,
                                           cc::AstQualifiedType to)
{
    cc::AstQualifiedType from = AST_NODE(n)->ty;
    cc::Value a, b;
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
            AST_TYPE_KIND(c, from) != AST_TYPE_KIND(c, to))
            exact = false;
        if (a.kind == cc::CcValueInteger) {
            U128 magnitude;
            if (cc::type_is_signed(c, from) && a.i < 0) {
                magnitude = static_cast<U128>(0) - static_cast<U128>(a.i);
            } else {
                magnitude = static_cast<U128>(a.i);
            }
            unsigned bits =
                128u - static_cast<unsigned>(
                           cc::count_leading_zeros_128(magnitude, 128));
            unsigned precision =
                AST_TYPE_KIND(c, to) == cc::AstTypeFloat16    ? 11
                : AST_TYPE_KIND(c, to) == cc::AstTypeBfloat16 ? 8
                : AST_TYPE_KIND(c, to) == cc::AstTypeFloat    ? 24
                : AST_TYPE_KIND(c, to) == cc::AstTypeDouble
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
        char *wide;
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
    while (AST_NODE(n)->op == cc::AstNodeCast)
        n = AST_NODE(n)->a;
    if (AST_NODE(n)->op != cc::AstNodeString ||
        c->strs[AST_NODE(n)->a].esz != 1)
        return false;
    *s = reinterpret_cast<const unsigned char *>(c->strs[AST_NODE(n)->a].s);
    *count = c->strs[AST_NODE(n)->a].n;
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
    const VfoldRow *row;
    cc::Value a;
    const char *nm;
    int l;

    while (AST_NODE(f)->op == cc::AstNodeCast ||
           AST_NODE(f)->op == cc::AstNodeAddress)
        f = AST_NODE(f)->a;
    if (AST_NODE(f)->op != cc::AstNodeVariable ||
        (c->syms[AST_NODE(f)->a].kind != cc::AstSymbolFunction &&
         c->syms[AST_NODE(f)->a].kind != cc::AstSymbolBuiltin) ||
        c->syms[AST_NODE(f)->a].sc == cc::AstStorageStatic)
        return false;
    if (c->syms[AST_NODE(f)->a].kind == cc::AstSymbolBuiltin) {
        nm = cc::builtin_table_get()[c->syms[AST_NODE(f)->a].val].name;
        l = static_cast<int>(strlen(nm));
    } else {
        nm = cc::identifier_name(c->syms[AST_NODE(f)->a].name, &l);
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
    case vfold_strlen: {
        uint32_t s;

        if (x->c != 1)
            return false;
        s = arg[0];
        while (AST_NODE(s)->op == cc::AstNodeCast)
            s = AST_NODE(s)->a;
        if (AST_NODE(s)->op != cc::AstNodeString ||
            c->strs[AST_NODE(s)->a].esz != 1)
            return false;
        v->kind = cc::CcValueInteger;
        v->ice = false;
        v->i = static_cast<I128>(strlen(c->strs[AST_NODE(s)->a].s));
        return true;
    }
    case vfold_strcmp:
    case vfold_strncmp:
    case vfold_memcmp: {
        const unsigned char *p, *q;
        uint32_t np, nq;
        U128 limit = ~static_cast<U128>(0);
        bool ice = true;

        if (x->c != 2 + (row->op != vfold_strcmp) ||
            !cc::string_literal_bytes(c, arg[0], &p, &np) ||
            !cc::string_literal_bytes(c, arg[1], &q, &nq))
            return false;
        if (row->op != vfold_strcmp) {
            if (!cc::constant_eval(c, arg[2], &a) ||
                a.kind != cc::CcValueInteger)
                return false;
            limit = static_cast<U128>(a.i);
            ice = a.ice;
        }
        v->kind = cc::CcValueInteger;
        v->ice = ice;
        v->i = 0;
        for (U128 i = 0; i < limit; i++) {
            if (i >= np || i >= nq)
                return false; /* reads past an array: not a constant */
            if (p[i] != q[i]) {
                v->i = -1;
                if (p[i] > q[i])
                    v->i = 1;
                return true;
            }
            if (!p[i] && row->op != vfold_memcmp)
                break;
        }
        return true;
    }
    case vfold_absolute: {
        U128 magnitude;

        if (x->c != 1 || !cc::constant_eval(c, arg[0], &a) ||
            a.kind != cc::CcValueInteger ||
            !vfold_integer(
                vfold_absolute, static_cast<U128>(a.i),
                static_cast<unsigned>(cc::type_size(c, AST_NODE(arg[0])->ty)) *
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

CC_PRIVATE bool constant_eval(cc::Context *c, uint32_t n, cc::Value *v)
{
    const cc::Node *x = AST_NODE(n);
    cc::Value a, b;

    memset(v, 0, sizeof(*v));
    if (x->op == cc::AstNodeBitintNumber ||
        ((x->op == cc::AstNodeCast || x->op == cc::AstNodeUnary) &&
         (cc::type_is_bitint(c, x->ty) ||
          cc::type_is_bitint(c, AST_NODE(x->a)->ty))) ||
        (x->op == cc::AstNodeBinary &&
         (cc::type_is_bitint(c, AST_NODE(x->a)->ty) ||
          cc::type_is_bitint(c, AST_NODE(x->b)->ty))))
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
            (AST_QUALIFIED_TYPE_QUALIFIERS(s->ty) &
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
                           a.i, cc::type_is_signed(c, AST_NODE(x->a)->ty),
                           cc::float_precision_bits(c, to)));
                return true;
            }
            if (cc::type_is_signed(c, AST_NODE(x->a)->ty)) {
                v->f = static_cast<double>(a.i);
            } else {
                v->f = static_cast<double>(static_cast<U128>(a.i));
            }
            if (AST_TYPE_KIND(c, to) == cc::AstTypeBfloat16)
                v->f = common::bf_to_d(
                    common::softfloat_to_bfloat16(common::softfloat_of_integer(
                        a.i, cc::type_is_signed(c, AST_NODE(x->a)->ty))));
            else if (AST_TYPE_KIND(c, to) == cc::AstTypeFloat16)
                v->f = common::h_to_d(
                    common::softfloat_to_half(common::softfloat_of_integer(
                        a.i, cc::type_is_signed(c, AST_NODE(x->a)->ty))));
            else if (AST_TYPE_KIND(c, to) == cc::AstTypeFloat) {
                if (cc::type_is_signed(c, AST_NODE(x->a)->ty)) {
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
            else if (AST_TYPE_KIND(c, to) == cc::AstTypeBfloat16)
                v->f = common::bf_to_d(common::softfloat_to_bfloat16(
                    cc::constant_float128_get(&a, true))),
                v->ld = false;
            else if (AST_TYPE_KIND(c, to) == cc::AstTypeFloat16)
                v->f = common::h_to_d(common::softfloat_to_half(
                    cc::constant_float128_get(&a, true))),
                v->ld = false;
            else if (a.ld && AST_TYPE_KIND(c, to) == cc::AstTypeFloat)
                v->f = common::softfloat_to_float(a.q),
                v->ld = false; /* one rounding */
            else if (AST_TYPE_KIND(c, to) == cc::AstTypeFloat)
                v->f = static_cast<float>(a.f);
            else
                v->ld = false; /* f already holds the nearest double */
            return true;
        case cc::AstCastPointerToInteger:
            v->ice = false;
            if (a.kind == cc::CcValueInteger)
                v->i = cc::constant_truncate(c, a.i, to);
            else if (cc::type_size(c, to) < 8)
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
            v->i =
                cc::constant_truncate(c,
                                      static_cast<I128>(static_cast<U128>(0) -
                                                        static_cast<U128>(a.i)),
                                      x->ty);
            break;
        case lex::LexTokenTilde:
            v->i = cc::constant_truncate(c, ~a.i, x->ty);
            break;
        case lex::LexTokenExclamation:
            v->i = a.i == 0;
            break;
        }
        return true;
    case cc::
        AstNodeCompoundLiteral: /* (AST_TYPE){ v } of scalar type: its value */
        if (!cc::type_is_scalar(c, x->ty) || !x->a)
            return false;
        if (AST_NODE(x->a)->op == cc::AstNodeInitializer)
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
        cc::AstQualifiedType lt = AST_NODE(x->a)->ty, rt;
        bool ok;

        if (!cc::constant_eval(c, x->a, &a) || !cc::constant_eval(c, x->b, &b))
            return false;
        rt = AST_NODE(x->b)->ty;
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
            /* an address cast to a 64-bit integer, plus or minus an integer: a relocation */
            if ((op == lex::LexTokenPlus || op == lex::LexTokenMinus) &&
                cc::type_size(c, x->ty) == 8 &&
                ((a.kind == cc::CcValueAddress &&
                  b.kind == cc::CcValueInteger) ||
                 (op == lex::LexTokenPlus && a.kind == cc::CcValueInteger &&
                  b.kind == cc::CcValueAddress))) {
                const cc::Value *pv = a.kind == cc::CcValueAddress ? &a : &b,
                                *iv = a.kind == cc::CcValueAddress ? &b : &a;
                I128 d;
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
        if ((a.kind == cc::CcValueFloat || b.kind == cc::CcValueFloat) &&
            (a.ld || b.ld || cc::type_is_float128(c, x->ty) ||
             cc::type_is_float128(c, AST_NODE(x->a)->ty) ||
             cc::type_is_float128(c, AST_NODE(x->b)->ty))) {
            int p;
            if (cc::float_precision_bits(c, AST_NODE(x->a)->ty) <
                cc::float_precision_bits(c, AST_NODE(x->b)->ty)) {
                p = cc::float_precision_bits(c, AST_NODE(x->a)->ty);
            } else {
                p = cc::float_precision_bits(c, AST_NODE(x->b)->ty);
            }
            U128 l = common::softfloat_to_precision(
                     cc::constant_float128_get(
                         &a, cc::type_is_signed(c, AST_NODE(x->a)->ty)),
                     p),
                 r = common::softfloat_to_precision(
                     cc::constant_float128_get(
                         &b, cc::type_is_signed(c, AST_NODE(x->b)->ty)),
                     p);
            int k = common::softfloat_compare(l, r);

            v->ice = false;
            v->ld = false;
            switch (op) {
            case lex::LexTokenPlus:
                cc::constant_float128_set(
                    v, common::softfloat_add_with_precision(l, r, p));
                break;
            case lex::LexTokenMinus:
                cc::constant_float128_set(
                    v, common::softfloat_subtract_with_precision(l, r, p));
                break;
            case lex::LexTokenStar:
                cc::constant_float128_set(
                    v, common::softfloat_multiply_with_precision(l, r, p));
                break;
            case lex::LexTokenSlash:
                cc::constant_float128_set(
                    v, common::softfloat_divide_with_precision(l, r, p));
                break;
            case lex::LexTokenLess:
                v->i = k == -1;
                break;
            case lex::LexTokenLessEqual:
                v->i = k == -1 || k == 0;
                break;
            case lex::LexTokenGreater:
                v->i = k == 1;
                break;
            case lex::LexTokenGreaterEqual:
                v->i = k == 1 || k == 0;
                break;
            case lex::LexTokenEqualEqual:
                v->i = k == 0;
                break;
            case lex::LexTokenExclamationEqual:
                v->i = k != 0;
                break;
            default:
                return false;
            }
            if (v->kind != cc::CcValueFloat)
                v->kind = cc::CcValueInteger;
            return true;
        }
        if (a.kind == cc::CcValueFloat || b.kind == cc::CcValueFloat) {
            double l = a.kind == cc::CcValueFloat ? a.f
                                                  : static_cast<double>(a.i),
                   r = b.kind == cc::CcValueFloat ? b.f
                                                  : static_cast<double>(b.i);

            v->ice = false;
            switch (op) {
            case lex::LexTokenPlus:
                v->kind = cc::CcValueFloat, v->f = l + r;
                break;
            case lex::LexTokenMinus:
                v->kind = cc::CcValueFloat, v->f = l - r;
                break;
            case lex::LexTokenStar:
                v->kind = cc::CcValueFloat, v->f = l * r;
                break;
            case lex::LexTokenSlash:
                v->kind = cc::CcValueFloat, v->f = l / r;
                break;
            case lex::LexTokenLess:
                v->i = l < r;
                break;
            case lex::LexTokenLessEqual:
                v->i = l <= r;
                break;
            case lex::LexTokenGreater:
                v->i = l > r;
                break;
            case lex::LexTokenGreaterEqual:
                v->i = l >= r;
                break;
            case lex::LexTokenEqualEqual:
                v->i = l == r;
                break;
            case lex::LexTokenExclamationEqual:
                v->i = l != r;
                break;
            default:
                return false;
            }
            if (v->kind == cc::CcValueFloat &&
                AST_TYPE_KIND(c, x->ty) == cc::AstTypeBfloat16)
                v->f = common::bf_to_d(common::softfloat_to_bfloat16(
                    common::softfloat_of_double(v->f)));
            if (v->kind == cc::CcValueFloat &&
                AST_TYPE_KIND(c, x->ty) == cc::AstTypeFloat16)
                v->f = common::h_to_d(common::softfloat_to_half(
                    common::softfloat_of_double(v->f)));
            if (v->kind == cc::CcValueFloat &&
                AST_TYPE_KIND(c, x->ty) == cc::AstTypeFloat)
                v->f = static_cast<float>(v->f);
            return true;
        }
        {
            cc::AstQualifiedType ot =
                AST_NODE(x->a)
                    ->ty; /* operands are converted to the common type */
            bool sg = cc::type_is_signed(c, ot);
            I128 l = a.i, r = b.i;
            uint64_t bits = cc::type_integer_bits(c, ot);

            ok = true;
            switch (op) {
            case lex::LexTokenPlus:
                v->i = static_cast<I128>(static_cast<U128>(l) +
                                         static_cast<U128>(r));
                break;
            case lex::LexTokenMinus:
                v->i = static_cast<I128>(static_cast<U128>(l) -
                                         static_cast<U128>(r));
                break;
            case lex::LexTokenStar: {
                if (sg) {
                    v->i = l * r;
                } else {
                    v->i = static_cast<I128>(static_cast<U128>(l) *
                                             static_cast<U128>(r));
                }
            } break;
            case lex::LexTokenSlash:
            case lex::LexTokenPercent:
                if (r == 0)
                    return false;
                if (sg) {
                    if (op == lex::LexTokenSlash) {
                        v->i = l / r;
                    } else {
                        v->i = l % r;
                    }
                } else
                    v->i = static_cast<I128>(
                        op == lex::LexTokenSlash
                            ? static_cast<U128>(cc::constant_truncate(
                                  c, l, cc::type_unsigned(c, ot))) /
                                  static_cast<U128>(cc::constant_truncate(
                                      c, r, cc::type_unsigned(c, ot)))
                            : static_cast<U128>(cc::constant_truncate(
                                  c, l, cc::type_unsigned(c, ot))) %
                                  static_cast<U128>(cc::constant_truncate(
                                      c, r, cc::type_unsigned(c, ot))));
                break;
            case lex::LexTokenLessLess:
            case lex::LexTokenGreaterGreater: {
                /* as clang's C folding (shift-count-overflow warns): a count over the
				   width is width - 1, a negative count shifts the other way */
                uint64_t w = cc::type_integer_bits(c, x->ty);
                bool left = op == lex::LexTokenLessLess;

                if (r < 0) {
                    left = !left;
                    r = -r;
                }
                if (static_cast<U128>(r) >= w)
                    r = static_cast<I128>(w - 1);
                if (left)
                    v->i = static_cast<I128>(static_cast<U128>(l) << r);
                else {
                    if (cc::type_is_signed(c, x->ty)) {
                        v->i = l >> r;
                    } else {
                        v->i = static_cast<I128>(
                            static_cast<U128>(cc::constant_truncate(
                                c, l, cc::type_unsigned(c, x->ty))) >>
                            r);
                    }
                }
                break;
            }
            case lex::LexTokenAmpersand:
                v->i = l & r;
                break;
            case lex::LexTokenPipe:
                v->i = l | r;
                break;
            case lex::LexTokenCaret:
                v->i = l ^ r;
                break;
            case lex::LexTokenLess: {
                if (sg) {
                    v->i = static_cast<I128>(l < r);
                } else {
                    v->i = static_cast<I128>(
                        static_cast<U128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) <
                        static_cast<U128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LexTokenLessEqual: {
                if (sg) {
                    v->i = static_cast<I128>(l <= r);
                } else {
                    v->i = static_cast<I128>(
                        static_cast<U128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) <=
                        static_cast<U128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LexTokenGreater: {
                if (sg) {
                    v->i = static_cast<I128>(l > r);
                } else {
                    v->i = static_cast<I128>(
                        static_cast<U128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) >
                        static_cast<U128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LexTokenGreaterEqual: {
                if (sg) {
                    v->i = static_cast<I128>(l >= r);
                } else {
                    v->i = static_cast<I128>(
                        static_cast<U128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) >=
                        static_cast<U128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LexTokenEqualEqual:
                v->i = cc::constant_truncate(c, l, ot) ==
                       cc::constant_truncate(c, r, ot);
                break;
            case lex::LexTokenExclamationEqual:
                v->i = cc::constant_truncate(c, l, ot) !=
                       cc::constant_truncate(c, r, ot);
                break;
            default:
                ok = false;
            }
            (void)bits;
            if (!ok)
                return false;
            if (!cc::type_is_pointer(c, x->ty))
                v->i = cc::constant_truncate(c, v->i, x->ty);
            return true;
        }
    }
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr: {
        bool t;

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
        bool t, ice;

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
        uint32_t selected;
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
        if (AST_NODE(x->a)->op == cc::AstNodeLabelAddress)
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
        const Cstr *st;
        size_t sz;
        if (cc::type_is_integer(c, x->ty)) {
            sz = cc::type_size(c, x->ty);
        } else {
            sz = 0;
        }
        int64_t e;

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
CC_PRIVATE bool expression_is_null_pointer_constant(cc::Context *c, uint32_t n)
{
    const cc::Node *x = AST_NODE(n);
    cc::Value v;

    if (cc::type_is_integer(c, x->ty))
        return cc::constant_eval(c, n, &v) && v.kind == cc::CcValueInteger &&
               v.ice && v.i == 0;
    if (cc::type_is_pointer(c, x->ty) && x->op == cc::AstNodeCast &&
        (x->aux == cc::AstCastIntegerToPointer ||
         x->aux == cc::AstCastNullPointer ||
         x->aux == cc::AstCastPointerToPointer)) {
        cc::AstQualifiedType pt = AST_TYPE(c, x->ty)->base;

        if (AST_TYPE_KIND(c, pt) != cc::AstTypeVoid ||
            AST_QUALIFIED_TYPE_QUALIFIERS(pt))
            return false;
        if (x->aux == cc::AstCastPointerToPointer)
            return cc::expression_is_null_pointer_constant(c, x->a);
        return cc::constant_eval(c, n, &v) && v.kind == cc::CcValueInteger &&
               v.ice && v.i == 0;
    }
    return false;
}

/* int value of a constant expression (array sizes, widths, cases, enums) */
CC_PRIVATE bool constant_integer(cc::Context *c, uint32_t n, I128 *out)
{
    cc::Value v;

    if (!cc::constant_eval(c, n, &v) || v.kind != cc::CcValueInteger)
        return false;
    *out = v.i;
    return true;
}

} // namespace cc
