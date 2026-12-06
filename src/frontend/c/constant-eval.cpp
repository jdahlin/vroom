/* vcc front end: constant evaluation (integer constant expressions and foldable ones, as clang) */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"
#include "frontend/builtin-fold.h"
#include "common/span.h"

namespace cc
{

CC_PRIVATE i128 constant_truncate(cc::Context *c, i128 v,
                                  cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);
    unsigned bits;

    if (k == cc::AST_TYPE_BOOL)
        return v != 0;
    if (k == cc::AST_TYPE_POINTER)
        return static_cast<i128>(static_cast<uint64_t>(v));
    bits = cc::type_integer_bits(c, t);
    if (bits >= 128) {
        if (cc::type_is_signed(c, t)) {
            return v;
        } else {
            return static_cast<i128>(static_cast<u128>(v));
        }
    }
    {
        u128 m = (static_cast<u128>(1) << bits) - 1;
        u128 x = static_cast<u128>(v) & m;

        if (cc::type_is_signed(c, t) && (x >> (bits - 1)) & 1)
            return static_cast<i128>(x | ~m);
        return static_cast<i128>(x);
    }
}

/* the size pointer arithmetic on `ptr` steps by: 1 for void and function pointers (GNU) */
CC_PRIVATE uint64_t pointer_element_size(cc::Context *c,
                                         cc::ast_qualified_type ptr)
{
    cc::ast_qualified_type b = AST_TYPE(c, ptr)->base;
    int k = AST_TYPE_KIND(c, b);

    if (k == cc::AST_TYPE_VOID || k == cc::AST_TYPE_FUNCTION)
        return 1;
    return cc::type_size(c, b);
}

static bool constant_eval_address(cc::Context *c, uint32_t n, cc::Value *v);

CC_PRIVATE const cc::field *node_member_field(cc::Context *c, const cc::node *x)
{
    return &c->tags[x->b].f[x->c];
}

static bool constant_eval_address(cc::Context *c, uint32_t n, cc::Value *v)
{
    const cc::node *x = AST_NODE(n);

    memset(v, 0, sizeof(*v));
    switch (x->op) {
    case cc::AST_NODE_VARIABLE: {
        const cc::sym *s = &c->syms[x->a];

        if (s->kind == cc::AST_SYMBOL_FUNCTION ||
            (s->kind == cc::AST_SYMBOL_VARIABLE &&
             (s->flags & cc::AST_SYMBOL_FLAG_GLOBAL ||
              s->sc == cc::AST_STORAGE_STATIC))) {
            v->kind = cc::CC_VALUE_ADDRESS;
            v->sym = x->a;
            return true;
        }
        return false;
    }
    case cc::AST_NODE_STRING:
        v->kind = cc::CC_VALUE_ADDRESS;
        v->str = x->a + 1;
        return true;
    case cc::AST_NODE_COMPOUND_LITERAL:
        if (c->syms[x->b].flags & cc::AST_SYMBOL_FLAG_GLOBAL ||
            c->syms[x->b].sc == cc::AST_STORAGE_STATIC) {
            v->kind = cc::CC_VALUE_ADDRESS;
            v->sym = x->b;
            return true;
        }
        return false;
    case cc::AST_NODE_MEMBER: {
        const cc::field *f = cc::node_member_field(c, x);

        if (f->bitfield || !cc::constant_eval_address(c, x->a, v))
            return false;
        v->i += static_cast<i128>(f->off / 8);
        v->ice = false;
        return true;
    }
    case cc::AST_NODE_INDEX: {
        cc::Value b;

        if (!cc::constant_eval(c, x->a, v) || !cc::constant_eval(c, x->b, &b) ||
            b.kind != cc::CC_VALUE_INTEGER)
            return false;
        if (v->kind != cc::CC_VALUE_ADDRESS && v->kind != cc::CC_VALUE_INTEGER)
            return false;
        v->i += b.i * static_cast<i128>(
                          cc::pointer_element_size(c, AST_NODE(x->a)->ty));
        v->ice = false;
        return true;
    }
    case cc::AST_NODE_DEREFERENCE:
        if (!cc::constant_eval(c, x->a, v))
            return false;
        v->ice = false;
        return v->kind == cc::CC_VALUE_ADDRESS ||
               v->kind == cc::CC_VALUE_INTEGER;
    default:
        return false;
    }
}

static bool constant_is_float_literal(cc::Context *c, uint32_t n)
{
    while (AST_NODE(n)->op == cc::AST_NODE_CAST &&
           AST_NODE(n)->aux == cc::AST_CAST_NOP)
        n = AST_NODE(n)->a;
    return AST_NODE(n)->op == cc::AST_NODE_FLOAT_NUMBER;
}

/* binary128 folding: a value is exact at that precision (ld) or a double or an integer */
static void constant_float128_set(cc::Value *v, u128 q)
{
    v->kind = cc::CC_VALUE_FLOAT;
    v->ld = true;
    v->q = q;
    v->f = common::softfloat_to_double(q);
}
static u128 constant_float128_get(const cc::Value *v, bool sgn)
{
    if (v->kind == cc::CC_VALUE_INTEGER) {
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
    if (v->kind == cc::CC_VALUE_BITINT) {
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
    return v->kind == cc::CC_VALUE_ADDRESS && v->sym &&
           (c->syms[v->sym].flags & cc::AST_SYMBOL_FLAG_WEAK);
}

CC_PRIVATE int count_leading_zeros_128(u128 x, unsigned bits)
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
    const cc::node *x = AST_NODE(n);

    if (port::stack_guard_low())
        return false;
    if (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_NOP)
        return cc::constexpr_unwrap(c, x->a, out, ice);
    if (x->op == cc::AST_NODE_COMPOUND_LITERAL) {
        *ice = false;
        return cc::constexpr_unwrap(c, x->a, out, ice);
    }
    if (x->op == cc::AST_NODE_VARIABLE) {
        const cc::sym *s = &c->syms[x->a];

        if (!(s->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR) || !s->body ||
            (s->flags & cc::AST_SYMBOL_FLAG_INVALID))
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
    cc::ast_qualified_type ty;
    i128 integer;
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
    const cc::node *x = AST_NODE(n);
    cc::ConstexprObject obj;

    *out = VCC_LITERAL(cc::ConstexprObject, .ty = x->ty);
    switch (x->op) {
    case cc::AST_NODE_VARIABLE: {
        const cc::sym *s = &c->syms[x->a];

        if (!s->body || (s->flags & cc::AST_SYMBOL_FLAG_INVALID) ||
            s->kind != cc::AST_SYMBOL_VARIABLE)
            return false;
        if (!(s->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR)) {
            /* clang, static data only: a read of a const, non-volatile object with an
			   initializer (clk_main[0], ca[1].index), not an ICE (int e[ci[0]] is a
			   folded VLA), not for a constexpr definition (cc_constexpr_initializer_is_ok) */
            cc::ast_qualified_type t = s->ty;
            unsigned q = AST_QUALIFIED_TYPE_QUALIFIERS(t);

            while (cc::type_is_array(c, t))
                t = AST_TYPE(c, t)->base, q |= AST_QUALIFIED_TYPE_QUALIFIERS(t);
            if (!static_fold ||
                (q & (cc::AST_QUALIFIER_CONST | cc::AST_QUALIFIER_VOLATILE)) !=
                    cc::AST_QUALIFIER_CONST)
                return false;
            *ice = false;
        }
        out->init = s->body;
        return true;
    }
    case cc::AST_NODE_COMPLEX:
        out->init = n;
        *ice = false;
        return true;
    case cc::AST_NODE_COMPOUND_LITERAL: {
        uint32_t bad = 0;

        /* Static folding must validate the complete literal, including
		   unselected members and literals reached through comma operands. */
        if (static_fold && !cc::initializer_static_is_ok(c, x->ty, x->a, &bad))
            return false;
        out->init = x->a;
        *ice = false;
        return x->a != 0;
    }
    case cc::AST_NODE_CAST:
        if (x->aux != cc::AST_CAST_NOP && x->aux != cc::AST_CAST_ARRAY_DECAY)
            return false;
        return cc::constexpr_subobject(c, x->a, out, ice, static_fold);
    case cc::AST_NODE_COMMA: {
        uint32_t bad = 0;

        if (!static_fold ||
            !cc::initializer_static_is_ok(c, AST_NODE(x->a)->ty, x->a, &bad))
            return false;
        *ice = false;
        return cc::constexpr_subobject(c, x->b, out, ice, static_fold);
    }
    case cc::AST_NODE_MEMBER: {
        if (!cc::constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !cc::constexpr_object_unwrap(c, &obj, ice))
            return false;
        uint32_t init = obj.init;
        if (!init || AST_NODE(init)->op == cc::AST_NODE_ZERO)
            return true;
        if (AST_NODE(init)->op == cc::AST_NODE_COMPLEX && x->c < 2) {
            if (x->c) {
                out->init = AST_NODE(init)->b;
            } else {
                out->init = AST_NODE(init)->a;
            }
            return true;
        }
        if (AST_NODE(init)->op != cc::AST_NODE_INITIALIZER ||
            AST_NODE(init)->aux == 1 || x->c >= AST_NODE(init)->c ||
            (AST_NODE(init)->aux == 2 && AST_NODE(init)->a != x->c))
            return false;
        out->init = c->lists[AST_NODE(init)->b + x->c];
        return true;
    }
    case cc::AST_NODE_INDEX: {
        cc::Value v;

        if (!cc::constexpr_subobject(c, x->a, &obj, ice, static_fold) ||
            !cc::constexpr_object_unwrap(c, &obj, ice) ||
            !cc::constant_eval(c, x->b, &v) || v.kind != cc::CC_VALUE_INTEGER ||
            v.i < 0 ||
            static_cast<u128>(v.i) >=
                static_cast<u128>(cc::type_array_length(c, obj.ty)))
            return false;
        uint32_t init = obj.init;
        if (!init || AST_NODE(init)->op == cc::AST_NODE_ZERO)
            return true;
        if (AST_NODE(init)->op == cc::AST_NODE_STRING) {
            const cstr *str = &c->strs[AST_NODE(init)->a];
            i128 value = 0;

            if (static_cast<u128>(v.i) >= str->n)
                return false;
            for (unsigned k = 0; k < str->esz; k++)
                value |= static_cast<i128>(static_cast<unsigned char>(
                             str->s[static_cast<size_t>(v.i) * str->esz + k]))
                         << (8 * k);
            out->integer = cc::constant_truncate(c, value, x->ty);
            return true;
        }
        if (AST_NODE(init)->op != cc::AST_NODE_INITIALIZER ||
            AST_NODE(init)->aux != 1)
            return false;
        const uint32_t *a = &c->lists[AST_NODE(init)->b];

        for (uint32_t i = 0; i < AST_NODE(init)->c; i++)
            if (static_cast<u128>(v.i) >= a[3 * i] &&
                static_cast<u128>(v.i) <= a[3 * i + 1]) {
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

    if (port::stack_guard_low() || (AST_NODE(n)->op != cc::AST_NODE_MEMBER &&
                                    AST_NODE(n)->op != cc::AST_NODE_INDEX))
        return false;
    while (AST_NODE(root)->op == cc::AST_NODE_MEMBER ||
           AST_NODE(root)->op == cc::AST_NODE_INDEX ||
           AST_NODE(root)->op == cc::AST_NODE_CAST) {
        indexed |= AST_NODE(root)->op == cc::AST_NODE_INDEX;
        root = AST_NODE(root)->a;
    }
    /* Clang accepts compound-literal member selection here, but not an
	   indexed array compound literal. C23 constexpr arrays stay separate. */
    if (indexed && AST_NODE(root)->op == cc::AST_NODE_COMPOUND_LITERAL)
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

    while (AST_NODE(root)->op == cc::AST_NODE_MEMBER ||
           AST_NODE(root)->op == cc::AST_NODE_INDEX ||
           AST_NODE(root)->op == cc::AST_NODE_CAST)
        root = AST_NODE(root)->a;
    uint32_t sym =
        AST_NODE(root)->op == cc::AST_NODE_VARIABLE ? AST_NODE(root)->a : 0;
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
                v->kind = cc::CC_VALUE_FLOAT;
            } else {
                v->kind = cc::CC_VALUE_INTEGER;
            }
            v->i = obj.integer;
            ok = cc::type_is_scalar(c, obj.ty);
        }
    }
    cc::constant_eval_path = frame.prev;
    if (ok)
        v->ice = ice && (v->kind == cc::CC_VALUE_INTEGER ||
                         v->kind == cc::CC_VALUE_BITINT);
    return ok;
}

/* Constant-initializer grammar. Ordinary const variables can be folded as an
   extension elsewhere, but cannot make a constexpr definition valid. */
CC_PRIVATE bool constexpr_initializer_is_ok(cc::Context *c, uint32_t n)
{
    const cc::node *x;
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
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_BITINT_NUMBER:
        return !(x->aux & cc::AST_NUMBER_NOT_CONSTEXPR);
    case cc::AST_NODE_FLOAT_NUMBER:
    case cc::AST_NODE_ZERO:
    case cc::AST_NODE_STRING:
        return true;
    case cc::AST_NODE_INITIALIZER: {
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
    case cc::AST_NODE_VARIABLE: {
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
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_INDEX:
        if (cc::bit_cast_is_constant(c, n))
            return true;
        return cc::constant_eval(c, n, &v) &&
               cc::constexpr_subobject(c, n, &obj, &ice, false) &&
               obj.init != n && cc::constexpr_initializer_is_ok(c, obj.init);
    case cc::AST_NODE_COMPOUND_LITERAL:
        return cc::constexpr_initializer_is_ok(c, x->a);
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_UNARY:
        if (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_BIT_CAST)
            return cc::bit_cast_is_constant(c, n);
        return cc::constexpr_initializer_is_ok(c, x->a) &&
               cc::constant_eval(c, n, &v);
    case cc::AST_NODE_BINARY:
        return cc::constexpr_initializer_is_ok(c, x->a) &&
               cc::constexpr_initializer_is_ok(c, x->b) &&
               cc::constant_eval(c, n, &v);
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
        if (!cc::constexpr_initializer_is_ok(c, x->a) ||
            !cc::constant_eval(c, x->a, &v))
            return false;
        if ((v.kind == cc::CC_VALUE_INTEGER &&
             (v.i != 0) == (x->op == cc::AST_NODE_LOGICAL_OR)) ||
            ((v.kind == cc::CC_VALUE_FLOAT || v.kind == cc::CC_VALUE_BITINT) &&
             cc::value_is_nonzero(c, &v) == (x->op == cc::AST_NODE_LOGICAL_OR)))
            return true;
        return cc::constexpr_initializer_is_ok(c, x->b) &&
               cc::constant_eval(c, n, &v);
    case cc::AST_NODE_CONDITIONAL:
        if (!cc::constexpr_initializer_is_ok(c, x->a) ||
            !cc::constant_eval(c, x->a, &v))
            return false;
        return cc::constexpr_initializer_is_ok(
                   c, (v.kind == cc::CC_VALUE_INTEGER
                           ? v.i != 0
                           : cc::value_is_nonzero(c, &v))
                          ? (x->b ? x->b : x->a)
                          : x->c) &&
               cc::constant_eval(c, n, &v);
    case cc::AST_NODE_COMPLEX:
        return cc::constexpr_initializer_is_ok(c, x->a) &&
               cc::constexpr_initializer_is_ok(c, x->b);
    case cc::AST_NODE_BUILTIN:
        return cc::constant_eval(c, n, &v) &&
               (v.ice || x->aux == cc::CC_BUILTIN_INF ||
                x->aux == cc::CC_BUILTIN_INFF ||
                x->aux == cc::CC_BUILTIN_HUGE_VAL ||
                x->aux == cc::CC_BUILTIN_HUGE_VALF ||
                x->aux == cc::CC_BUILTIN_NAN || x->aux == cc::CC_BUILTIN_NANF ||
                x->aux == cc::CC_BUILTIN_NANS);
    default:
        return false;
    }
}

static bool constexpr_type_is_variably_modified(cc::Context *c,
                                                cc::ast_qualified_type t)
{
    while (cc::type_is_array(c, t) || cc::type_is_pointer(c, t)) {
        if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_VLA)
            return true;
        t = AST_TYPE(c, t)->base;
    }
    return false;
}

/* Constraints apply recursively to array elements and aggregate members, but
   not through pointers: pointer-to-volatile is a valid constexpr null pointer. */
CC_PRIVATE bool constexpr_type_is_valid(cc::Context *c,
                                        cc::ast_qualified_type t)
{
    if ((AST_QUALIFIED_TYPE_QUALIFIERS(t) &
         (cc::AST_QUALIFIER_VOLATILE | cc::AST_QUALIFIER_RESTRICT)) ||
        (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC) ||
        cc::constexpr_type_is_variably_modified(c, t))
        return false;
    if (cc::type_is_array(c, t))
        return cc::constexpr_type_is_valid(c, AST_TYPE(c, t)->base);
    if (cc::type_is_record(c, t)) {
        const cc::tag *r = &c->tags[AST_TYPE(c, t)->aux];

        for (const auto &entry : r->fields_range())
            if (!cc::constexpr_type_is_valid(c, entry.ty))
                return false;
    }
    return true;
}

/* Called before the implicit initialization conversion, so an explicit cast
   remains a deliberate rounding/truncation in the source expression. */
CC_PRIVATE void constexpr_conversion_check(cc::Context *c, uint32_t n,
                                           cc::ast_qualified_type to)
{
    cc::ast_qualified_type from = AST_NODE(n)->ty;
    cc::Value a, b;
    bool exact = true;

    if (cc::type_is_pointer(c, to)) {
        if (cc::constant_eval(c, n, &a) &&
            (a.kind == cc::CC_VALUE_ADDRESS ||
             (a.kind == cc::CC_VALUE_INTEGER && a.i != 0)))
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
    if (cc::type_is_integer(c, to) && a.kind == cc::CC_VALUE_FLOAT) {
        cc::report_error(c, cc::expression_location(c, n),
                         "constexpr initializer for type '%s' is of type '%s'",
                         cc::tyname(c, to), cc::tyname(c, from));
        return;
    }
    if (a.kind == cc::CC_VALUE_BITINT)
        exact = cc::bitint_conversion_is_exact(c, &a, from, to);
    else if (cc::type_is_integer(c, to) && a.kind == cc::CC_VALUE_INTEGER) {
        if (cc::type_is_bitint(c, to)) {
            exact = (cc::type_is_signed(c, to) ||
                     !cc::type_is_signed(c, from) || a.i >= 0);
        } else {
            exact = cc::constant_truncate(c, a.i, to) == a.i;
        }
    } else if (cc::type_is_float(c, to) && (a.kind == cc::CC_VALUE_INTEGER ||
                                            a.kind == cc::CC_VALUE_FLOAT)) {
        uint32_t converted = cc::conversion_apply(c, n, to);

        if (!cc::constant_eval(c, converted, &b) ||
            b.kind != cc::CC_VALUE_FLOAT)
            return;
        u128 aq = cc::constant_float128_get(&a, cc::type_is_signed(c, from)),
             bq = cc::constant_float128_get(&b, true);

        exact =
            (common::softfloat_is_nan(aq) && common::softfloat_is_nan(bq)) ||
            common::softfloat_compare(aq, bq) == 0;
        if (common::softfloat_is_nan(aq) &&
            !(aq & (static_cast<u128>(1) << 111)) &&
            AST_TYPE_KIND(c, from) != AST_TYPE_KIND(c, to))
            exact = false;
        if (a.kind == cc::CC_VALUE_INTEGER) {
            u128 magnitude;
            if (cc::type_is_signed(c, from) && a.i < 0) {
                magnitude = static_cast<u128>(0) - static_cast<u128>(a.i);
            } else {
                magnitude = static_cast<u128>(a.i);
            }
            unsigned bits =
                128u - static_cast<unsigned>(
                           cc::count_leading_zeros_128(magnitude, 128));
            unsigned precision =
                AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT16    ? 11
                : AST_TYPE_KIND(c, to) == cc::AST_TYPE_BFLOAT16 ? 8
                : AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT    ? 24
                : AST_TYPE_KIND(c, to) == cc::AST_TYPE_DOUBLE
                    ? 53
                    : static_cast<unsigned>(cc::float_precision_bits(c, to)) +
                          1;

            /* Converting back can saturate at an integer endpoint and conceal rounding. */
            if (bits > precision &&
                (magnitude &
                 ((static_cast<u128>(1) << (bits - precision)) - 1)))
                exact = false;
        }
    }
    if (!exact) {
        char value[96];
        char *wide;
        if (a.kind == cc::CC_VALUE_BITINT) {
            wide = cc::bitint_value_format(c, &a, from);
        } else {
            wide = nullptr;
        }

        if (a.kind == cc::CC_VALUE_INTEGER)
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
    while (AST_NODE(n)->op == cc::AST_NODE_CAST)
        n = AST_NODE(n)->a;
    if (AST_NODE(n)->op != cc::AST_NODE_STRING ||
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
static bool library_call_fold(cc::Context *c, const cc::node *x, cc::Value *v)
{
    const uint32_t *arg = &c->lists[x->b];
    uint32_t f = x->a;
    std::array<char, 64> spelling;
    const vfold_row *row;
    cc::Value a;
    const char *nm;
    int l;

    while (AST_NODE(f)->op == cc::AST_NODE_CAST ||
           AST_NODE(f)->op == cc::AST_NODE_ADDRESS)
        f = AST_NODE(f)->a;
    if (AST_NODE(f)->op != cc::AST_NODE_VARIABLE ||
        (c->syms[AST_NODE(f)->a].kind != cc::AST_SYMBOL_FUNCTION &&
         c->syms[AST_NODE(f)->a].kind != cc::AST_SYMBOL_BUILTIN) ||
        c->syms[AST_NODE(f)->a].sc == cc::AST_STORAGE_STATIC)
        return false;
    if (c->syms[AST_NODE(f)->a].kind == cc::AST_SYMBOL_BUILTIN) {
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
        while (AST_NODE(s)->op == cc::AST_NODE_CAST)
            s = AST_NODE(s)->a;
        if (AST_NODE(s)->op != cc::AST_NODE_STRING ||
            c->strs[AST_NODE(s)->a].esz != 1)
            return false;
        v->kind = cc::CC_VALUE_INTEGER;
        v->ice = false;
        v->i = static_cast<i128>(strlen(c->strs[AST_NODE(s)->a].s));
        return true;
    }
    case vfold_strcmp:
    case vfold_strncmp:
    case vfold_memcmp: {
        const unsigned char *p, *q;
        uint32_t np, nq;
        u128 limit = ~static_cast<u128>(0);
        bool ice = true;

        if (x->c != 2 + (row->op != vfold_strcmp) ||
            !cc::string_literal_bytes(c, arg[0], &p, &np) ||
            !cc::string_literal_bytes(c, arg[1], &q, &nq))
            return false;
        if (row->op != vfold_strcmp) {
            if (!cc::constant_eval(c, arg[2], &a) ||
                a.kind != cc::CC_VALUE_INTEGER)
                return false;
            limit = static_cast<u128>(a.i);
            ice = a.ice;
        }
        v->kind = cc::CC_VALUE_INTEGER;
        v->ice = ice;
        v->i = 0;
        for (u128 i = 0; i < limit; i++) {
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
        u128 magnitude;

        if (x->c != 1 || !cc::constant_eval(c, arg[0], &a) ||
            a.kind != cc::CC_VALUE_INTEGER ||
            !vfold_integer(
                vfold_absolute, static_cast<u128>(a.i),
                static_cast<unsigned>(cc::type_size(c, AST_NODE(arg[0])->ty)) *
                    8,
                &magnitude))
            return false;
        v->kind = cc::CC_VALUE_INTEGER;
        v->ice = a.ice;
        v->i = cc::constant_truncate(c, static_cast<i128>(magnitude), x->ty);
        return true;
    }
    default:
        return false;
    }
}

CC_PRIVATE bool constant_eval(cc::Context *c, uint32_t n, cc::Value *v)
{
    const cc::node *x = AST_NODE(n);
    cc::Value a, b;

    memset(v, 0, sizeof(*v));
    if (x->op == cc::AST_NODE_BITINT_NUMBER ||
        ((x->op == cc::AST_NODE_CAST || x->op == cc::AST_NODE_UNARY) &&
         (cc::type_is_bitint(c, x->ty) ||
          cc::type_is_bitint(c, AST_NODE(x->a)->ty))) ||
        (x->op == cc::AST_NODE_BINARY &&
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
    case cc::AST_NODE_NUMBER:
        v->kind = cc::CC_VALUE_INTEGER;
        v->i = c->ipool[x->a];
        v->ice = !(x->aux & cc::AST_NUMBER_NOT_ICE);
        return true;
    case cc::AST_NODE_FLOAT_NUMBER:
        v->kind = cc::CC_VALUE_FLOAT;
        v->f = c->fpool[x->a];
        if (cc::type_is_float128(c, x->ty))
            v->q = cc::float_pool_float128(c, x->a), v->ld = true;
        v->ice = true; /* only as the operand of a cast; arithmetic clears it */
        return true;
    case cc::AST_NODE_ZERO: {
        if (cc::type_is_float(c, x->ty)) {
            v->kind = cc::CC_VALUE_FLOAT;
        } else {
            v->kind = cc::CC_VALUE_INTEGER;
        }
    }
        v->ice = true;
        return cc::type_is_scalar(c, x->ty);
    case cc::AST_NODE_MEMBER:
        return cc::constexpr_value(c, n, v) || cc::bit_cast_value(c, n, v);
    case cc::AST_NODE_VARIABLE: {
        /* a const integer variable with a constant initializer folds (not an ICE) */
        const cc::sym *s = &c->syms[x->a];

        if (s->kind == cc::AST_SYMBOL_VARIABLE &&
            (AST_QUALIFIED_TYPE_QUALIFIERS(s->ty) &
             (cc::AST_QUALIFIER_CONST | cc::AST_QUALIFIER_VOLATILE)) ==
                cc::AST_QUALIFIER_CONST &&
            (cc::type_is_integer(c, s->ty) ||
             (s->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR)) &&
            s->body && !(s->flags & cc::AST_SYMBOL_FLAG_INVALID)) {
            for (cc::ConstantEvalGuard *p = cc::constant_eval_path; p;
                 p = p->prev)
                if (p->owner == c && p->sym == x->a)
                    return false;
            cc::ConstantEvalGuard frame = {
                .prev = cc::constant_eval_path, .sym = x->a, .owner = c};

            cc::constant_eval_path = &frame;
            bool ok = cc::constant_eval(c, s->body, v) &&
                      (v->kind == cc::CC_VALUE_INTEGER ||
                       v->kind == cc::CC_VALUE_BITINT ||
                       (s->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR));
            cc::constant_eval_path = frame.prev;
            if (ok) {
                v->ice = (s->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR) &&
                         (v->kind == cc::CC_VALUE_INTEGER ||
                          v->kind == cc::CC_VALUE_BITINT);
                return true;
            }
        }
        return false;
    }
    case cc::AST_NODE_CAST: {
        cc::ast_qualified_type to = x->ty;

        switch (x->aux) {
        case cc::AST_CAST_ARRAY_DECAY:
        case cc::AST_CAST_FUNCTION_DECAY:
            return cc::constant_eval_address(c, x->a, v);
        case cc::AST_CAST_VOID:
            return false;
        case cc::AST_CAST_NULL_POINTER:
            v->kind = cc::CC_VALUE_INTEGER;
            v->ice = cc::constant_eval(c, x->a, &a) && a.ice;
            return true;
        case cc::AST_CAST_BIT_CAST:
            return cc::bit_cast_value(c, n, v);
        case cc::AST_CAST_UNION:
        case cc::AST_CAST_SPLAT:
            return false;
        }
        if (!cc::constant_eval(c, x->a, &a))
            return false;
        *v = a;
        switch (x->aux) {
        case cc::AST_CAST_NOP:
            if (a.kind == cc::CC_VALUE_INTEGER && !cc::type_is_pointer(c, to))
                v->i = cc::constant_truncate(c, a.i, to);
            return true;
        case cc::AST_CAST_INTEGER:
            if (a.kind == cc::CC_VALUE_ADDRESS && a.sublabel &&
                cc::type_size(c, to) >= 4)
                return true; /* a label difference, as a 4- or 8-byte word */
            if (a.kind != cc::CC_VALUE_INTEGER)
                return false;
            v->i = cc::constant_truncate(c, a.i, to);
            return true;
        case cc::AST_CAST_BOOL:
            v->kind = cc::CC_VALUE_INTEGER;
            if (a.kind == cc::CC_VALUE_INTEGER)
                v->i = a.i != 0;
            else if (a.kind == cc::CC_VALUE_FLOAT)
                v->i = cc::value_is_nonzero(c, &a),
                v->ice = cc::constant_is_float_literal(c, x->a);
            else if (cc::value_is_weak(c, &a))
                return false;
            else
                v->i = 1,
                v->ice = false; /* address of an object is never null */
            v->sym = v->str = v->label = 0;
            return true;
        case cc::AST_CAST_INTEGER_TO_FLOAT:
            if (a.kind != cc::CC_VALUE_INTEGER)
                return false;
            v->kind = cc::CC_VALUE_FLOAT;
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
                v->f = static_cast<double>(static_cast<u128>(a.i));
            }
            if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_BFLOAT16)
                v->f = common::bf_to_d(
                    common::softfloat_to_bfloat16(common::softfloat_of_integer(
                        a.i, cc::type_is_signed(c, AST_NODE(x->a)->ty))));
            else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT16)
                v->f = common::h_to_d(
                    common::softfloat_to_half(common::softfloat_of_integer(
                        a.i, cc::type_is_signed(c, AST_NODE(x->a)->ty))));
            else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT) {
                if (cc::type_is_signed(c, AST_NODE(x->a)->ty)) {
                    v->f = static_cast<double>(static_cast<float>(a.i));
                } else {
                    v->f = static_cast<double>(
                        static_cast<float>(static_cast<u128>(a.i)));
                }
            } /* one rounding */
            return true;
        case cc::AST_CAST_FLOAT_TO_INTEGER:
            if (a.kind != cc::CC_VALUE_FLOAT)
                return false;
            v->kind = cc::CC_VALUE_INTEGER;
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
        case cc::AST_CAST_FLOAT_TO_FLOAT:
            if (a.kind != cc::CC_VALUE_FLOAT)
                return false;
            if (a.ld && common::softfloat_is_nan(a.q))
                a.q |= static_cast<u128>(1) << 111;
            v->ice = false;
            if (cc::type_is_float128(c, to))
                cc::constant_float128_set(
                    v, common::softfloat_to_precision(
                           cc::constant_float128_get(&a, true),
                           cc::float_precision_bits(c, to)));
            else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_BFLOAT16)
                v->f = common::bf_to_d(common::softfloat_to_bfloat16(
                    cc::constant_float128_get(&a, true))),
                v->ld = false;
            else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT16)
                v->f = common::h_to_d(common::softfloat_to_half(
                    cc::constant_float128_get(&a, true))),
                v->ld = false;
            else if (a.ld && AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT)
                v->f = common::softfloat_to_float(a.q),
                v->ld = false; /* one rounding */
            else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT)
                v->f = static_cast<float>(a.f);
            else
                v->ld = false; /* f already holds the nearest double */
            return true;
        case cc::AST_CAST_POINTER_TO_INTEGER:
            v->ice = false;
            if (a.kind == cc::CC_VALUE_INTEGER)
                v->i = cc::constant_truncate(c, a.i, to);
            else if (cc::type_size(c, to) < 8)
                return false;
            return true;
        case cc::AST_CAST_INTEGER_TO_POINTER:
            if (a.kind == cc::CC_VALUE_INTEGER)
                v->i = static_cast<i128>(static_cast<uint64_t>(a.i));
            /* (void *)ICE stays an ICE for null pointer constant purposes */
            return true;
        case cc::AST_CAST_POINTER_TO_POINTER:
            return true;
        }
        return false;
    }
    case cc::AST_NODE_UNARY:
        if (!cc::constant_eval(c, x->a, &a))
            return false;
        *v = a;
        if (a.kind == cc::CC_VALUE_FLOAT) {
            v->ice = false;
            if (x->aux == lex::LEX_TOKEN_MINUS)
                v->f = -a.f, v->q = a.q ^ Q_SIGN;
            else if (x->aux == lex::LEX_TOKEN_EXCLAMATION)
                v->kind = cc::CC_VALUE_INTEGER,
                v->i = !cc::value_is_nonzero(c, &a), v->ld = false;
            return true;
        }
        if (a.kind == cc::CC_VALUE_ADDRESS) {
            if (x->aux == lex::LEX_TOKEN_EXCLAMATION &&
                !cc::value_is_weak(c, &a)) {
                v->kind = cc::CC_VALUE_INTEGER, v->i = 0, v->ice = false,
                v->sym = v->str = v->label = 0;
                return true;
            }
            return false;
        }
        switch (x->aux) {
        case lex::LEX_TOKEN_MINUS:
            v->i =
                cc::constant_truncate(c,
                                      static_cast<i128>(static_cast<u128>(0) -
                                                        static_cast<u128>(a.i)),
                                      x->ty);
            break;
        case lex::LEX_TOKEN_TILDE:
            v->i = cc::constant_truncate(c, ~a.i, x->ty);
            break;
        case lex::LEX_TOKEN_EXCLAMATION:
            v->i = a.i == 0;
            break;
        }
        return true;
    case cc::
        AST_NODE_COMPOUND_LITERAL: /* (AST_TYPE){ v } of scalar type: its value */
        if (!cc::type_is_scalar(c, x->ty) || !x->a)
            return false;
        if (AST_NODE(x->a)->op == cc::AST_NODE_INITIALIZER)
            return false;
        if (!cc::constant_eval(c, x->a, v))
            return false;
        v->ice = false;
        return true;
    case cc::
        AST_NODE_CALL: /* abs(-3), strlen("literal"): clang folds the library builtin */
        return cc::library_call_fold(c, x, v);
    case cc::AST_NODE_BINARY: {
        int op = x->aux;
        cc::ast_qualified_type lt = AST_NODE(x->a)->ty, rt;
        bool ok;

        if (!cc::constant_eval(c, x->a, &a) || !cc::constant_eval(c, x->b, &b))
            return false;
        rt = AST_NODE(x->b)->ty;
        v->kind = cc::CC_VALUE_INTEGER;
        v->ice = a.ice && b.ice;
        /* pointer arithmetic and comparisons */
        if (cc::type_is_pointer(c, lt) || cc::type_is_pointer(c, rt) ||
            a.kind == cc::CC_VALUE_ADDRESS || b.kind == cc::CC_VALUE_ADDRESS) {
            v->ice = false;
            if (cc::type_is_pointer(c, x->ty)) { /* ptr +- int */
                const cc::Value *pv = cc::type_is_pointer(c, lt) ? &a : &b,
                                *iv = cc::type_is_pointer(c, lt) ? &b : &a;
                uint64_t es = cc::pointer_element_size(
                    c, cc::type_is_pointer(c, lt) ? lt : rt);

                if (iv->kind != cc::CC_VALUE_INTEGER)
                    return false;
                *v = *pv;
                v->ice = false;
                v->i += (op == lex::LEX_TOKEN_MINUS ? -iv->i : iv->i) *
                        static_cast<i128>(es);
                return true;
            }
            if (op == lex::LEX_TOKEN_MINUS && cc::type_is_pointer(c, lt) &&
                cc::type_is_pointer(c, rt) && a.kind == cc::CC_VALUE_ADDRESS &&
                b.kind == cc::CC_VALUE_ADDRESS && a.label && b.label &&
                a.label != b.label && !a.sublabel && !b.sublabel) {
                /* &&l1 - &&l0 */
                *v = a;
                v->ice = false;
                v->sublabel = b.label;
                v->i = a.i - b.i;
                return true;
            }
            if (op == lex::LEX_TOKEN_MINUS && cc::type_is_pointer(c, lt) &&
                cc::type_is_pointer(c, rt)) {
                if (a.kind != b.kind || a.sym != b.sym || a.str != b.str ||
                    a.label != b.label)
                    return false;
                v->i = (a.i - b.i) /
                       static_cast<i128>(cc::pointer_element_size(c, lt));
                return true;
            }
            /* an address cast to a 64-bit integer, plus or minus an integer: a relocation */
            if ((op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS) &&
                cc::type_size(c, x->ty) == 8 &&
                ((a.kind == cc::CC_VALUE_ADDRESS &&
                  b.kind == cc::CC_VALUE_INTEGER) ||
                 (op == lex::LEX_TOKEN_PLUS && a.kind == cc::CC_VALUE_INTEGER &&
                  b.kind == cc::CC_VALUE_ADDRESS))) {
                const cc::Value *pv = a.kind == cc::CC_VALUE_ADDRESS ? &a : &b,
                                *iv = a.kind == cc::CC_VALUE_ADDRESS ? &b : &a;
                i128 d;
                if (op == lex::LEX_TOKEN_MINUS) {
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
            if (a.kind == cc::CC_VALUE_ADDRESS ||
                b.kind == cc::CC_VALUE_ADDRESS) {
                bool same = a.kind == b.kind && a.sym == b.sym &&
                            a.str == b.str && a.label == b.label;

                if (!same) {
                    /* &obj vs null */
                    if (((a.kind == cc::CC_VALUE_INTEGER && a.i == 0) ||
                         (b.kind == cc::CC_VALUE_INTEGER && b.i == 0)) &&
                        !cc::value_is_weak(c, &a) &&
                        !cc::value_is_weak(c, &b)) {
                        if (op == lex::LEX_TOKEN_EQUAL_EQUAL) {
                            v->i = 0;
                            return true;
                        }
                        if (op == lex::LEX_TOKEN_EXCLAMATION_EQUAL) {
                            v->i = 1;
                            return true;
                        }
                    }
                    return false;
                }
            }
            switch (op) {
            case lex::LEX_TOKEN_EQUAL_EQUAL:
                v->i = a.i == b.i;
                return true;
            case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
                v->i = a.i != b.i;
                return true;
            case lex::LEX_TOKEN_LESS:
                v->i = static_cast<u128>(a.i) < static_cast<u128>(b.i);
                return true;
            case lex::LEX_TOKEN_LESS_EQUAL:
                v->i = static_cast<u128>(a.i) <= static_cast<u128>(b.i);
                return true;
            case lex::LEX_TOKEN_GREATER:
                v->i = static_cast<u128>(a.i) > static_cast<u128>(b.i);
                return true;
            case lex::LEX_TOKEN_GREATER_EQUAL:
                v->i = static_cast<u128>(a.i) >= static_cast<u128>(b.i);
                return true;
            case lex::LEX_TOKEN_AMPERSAND:
            case lex::LEX_TOKEN_PIPE:
            case lex::LEX_TOKEN_CARET:
            case lex::LEX_TOKEN_PLUS:
            case lex::LEX_TOKEN_MINUS:
                if (a.kind == cc::CC_VALUE_INTEGER &&
                    b.kind == cc::CC_VALUE_INTEGER)
                    break; /* integers cast from pointers */
                return false;
            default:
                return false;
            }
        }
        if ((a.kind == cc::CC_VALUE_FLOAT || b.kind == cc::CC_VALUE_FLOAT) &&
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
            u128 l = common::softfloat_to_precision(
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
            case lex::LEX_TOKEN_PLUS:
                cc::constant_float128_set(
                    v, common::softfloat_add_with_precision(l, r, p));
                break;
            case lex::LEX_TOKEN_MINUS:
                cc::constant_float128_set(
                    v, common::softfloat_subtract_with_precision(l, r, p));
                break;
            case lex::LEX_TOKEN_STAR:
                cc::constant_float128_set(
                    v, common::softfloat_multiply_with_precision(l, r, p));
                break;
            case lex::LEX_TOKEN_SLASH:
                cc::constant_float128_set(
                    v, common::softfloat_divide_with_precision(l, r, p));
                break;
            case lex::LEX_TOKEN_LESS:
                v->i = k == -1;
                break;
            case lex::LEX_TOKEN_LESS_EQUAL:
                v->i = k == -1 || k == 0;
                break;
            case lex::LEX_TOKEN_GREATER:
                v->i = k == 1;
                break;
            case lex::LEX_TOKEN_GREATER_EQUAL:
                v->i = k == 1 || k == 0;
                break;
            case lex::LEX_TOKEN_EQUAL_EQUAL:
                v->i = k == 0;
                break;
            case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
                v->i = k != 0;
                break;
            default:
                return false;
            }
            if (v->kind != cc::CC_VALUE_FLOAT)
                v->kind = cc::CC_VALUE_INTEGER;
            return true;
        }
        if (a.kind == cc::CC_VALUE_FLOAT || b.kind == cc::CC_VALUE_FLOAT) {
            double l = a.kind == cc::CC_VALUE_FLOAT ? a.f
                                                    : static_cast<double>(a.i),
                   r = b.kind == cc::CC_VALUE_FLOAT ? b.f
                                                    : static_cast<double>(b.i);

            v->ice = false;
            switch (op) {
            case lex::LEX_TOKEN_PLUS:
                v->kind = cc::CC_VALUE_FLOAT, v->f = l + r;
                break;
            case lex::LEX_TOKEN_MINUS:
                v->kind = cc::CC_VALUE_FLOAT, v->f = l - r;
                break;
            case lex::LEX_TOKEN_STAR:
                v->kind = cc::CC_VALUE_FLOAT, v->f = l * r;
                break;
            case lex::LEX_TOKEN_SLASH:
                v->kind = cc::CC_VALUE_FLOAT, v->f = l / r;
                break;
            case lex::LEX_TOKEN_LESS:
                v->i = l < r;
                break;
            case lex::LEX_TOKEN_LESS_EQUAL:
                v->i = l <= r;
                break;
            case lex::LEX_TOKEN_GREATER:
                v->i = l > r;
                break;
            case lex::LEX_TOKEN_GREATER_EQUAL:
                v->i = l >= r;
                break;
            case lex::LEX_TOKEN_EQUAL_EQUAL:
                v->i = l == r;
                break;
            case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
                v->i = l != r;
                break;
            default:
                return false;
            }
            if (v->kind == cc::CC_VALUE_FLOAT &&
                AST_TYPE_KIND(c, x->ty) == cc::AST_TYPE_BFLOAT16)
                v->f = common::bf_to_d(common::softfloat_to_bfloat16(
                    common::softfloat_of_double(v->f)));
            if (v->kind == cc::CC_VALUE_FLOAT &&
                AST_TYPE_KIND(c, x->ty) == cc::AST_TYPE_FLOAT16)
                v->f = common::h_to_d(common::softfloat_to_half(
                    common::softfloat_of_double(v->f)));
            if (v->kind == cc::CC_VALUE_FLOAT &&
                AST_TYPE_KIND(c, x->ty) == cc::AST_TYPE_FLOAT)
                v->f = static_cast<float>(v->f);
            return true;
        }
        {
            cc::ast_qualified_type ot =
                AST_NODE(x->a)
                    ->ty; /* operands are converted to the common type */
            bool sg = cc::type_is_signed(c, ot);
            i128 l = a.i, r = b.i;
            uint64_t bits = cc::type_integer_bits(c, ot);

            ok = true;
            switch (op) {
            case lex::LEX_TOKEN_PLUS:
                v->i = static_cast<i128>(static_cast<u128>(l) +
                                         static_cast<u128>(r));
                break;
            case lex::LEX_TOKEN_MINUS:
                v->i = static_cast<i128>(static_cast<u128>(l) -
                                         static_cast<u128>(r));
                break;
            case lex::LEX_TOKEN_STAR: {
                if (sg) {
                    v->i = l * r;
                } else {
                    v->i = static_cast<i128>(static_cast<u128>(l) *
                                             static_cast<u128>(r));
                }
            } break;
            case lex::LEX_TOKEN_SLASH:
            case lex::LEX_TOKEN_PERCENT:
                if (r == 0)
                    return false;
                if (sg) {
                    if (op == lex::LEX_TOKEN_SLASH) {
                        v->i = l / r;
                    } else {
                        v->i = l % r;
                    }
                } else
                    v->i = static_cast<i128>(
                        op == lex::LEX_TOKEN_SLASH
                            ? static_cast<u128>(cc::constant_truncate(
                                  c, l, cc::type_unsigned(c, ot))) /
                                  static_cast<u128>(cc::constant_truncate(
                                      c, r, cc::type_unsigned(c, ot)))
                            : static_cast<u128>(cc::constant_truncate(
                                  c, l, cc::type_unsigned(c, ot))) %
                                  static_cast<u128>(cc::constant_truncate(
                                      c, r, cc::type_unsigned(c, ot))));
                break;
            case lex::LEX_TOKEN_LESS_LESS:
            case lex::LEX_TOKEN_GREATER_GREATER: {
                /* as clang's C folding (shift-count-overflow warns): a count over the
				   width is width - 1, a negative count shifts the other way */
                uint64_t w = cc::type_integer_bits(c, x->ty);
                bool left = op == lex::LEX_TOKEN_LESS_LESS;

                if (r < 0) {
                    left = !left;
                    r = -r;
                }
                if (static_cast<u128>(r) >= w)
                    r = static_cast<i128>(w - 1);
                if (left)
                    v->i = static_cast<i128>(static_cast<u128>(l) << r);
                else {
                    if (cc::type_is_signed(c, x->ty)) {
                        v->i = l >> r;
                    } else {
                        v->i = static_cast<i128>(
                            static_cast<u128>(cc::constant_truncate(
                                c, l, cc::type_unsigned(c, x->ty))) >>
                            r);
                    }
                }
                break;
            }
            case lex::LEX_TOKEN_AMPERSAND:
                v->i = l & r;
                break;
            case lex::LEX_TOKEN_PIPE:
                v->i = l | r;
                break;
            case lex::LEX_TOKEN_CARET:
                v->i = l ^ r;
                break;
            case lex::LEX_TOKEN_LESS: {
                if (sg) {
                    v->i = static_cast<i128>(l < r);
                } else {
                    v->i = static_cast<i128>(
                        static_cast<u128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) <
                        static_cast<u128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LEX_TOKEN_LESS_EQUAL: {
                if (sg) {
                    v->i = static_cast<i128>(l <= r);
                } else {
                    v->i = static_cast<i128>(
                        static_cast<u128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) <=
                        static_cast<u128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LEX_TOKEN_GREATER: {
                if (sg) {
                    v->i = static_cast<i128>(l > r);
                } else {
                    v->i = static_cast<i128>(
                        static_cast<u128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) >
                        static_cast<u128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LEX_TOKEN_GREATER_EQUAL: {
                if (sg) {
                    v->i = static_cast<i128>(l >= r);
                } else {
                    v->i = static_cast<i128>(
                        static_cast<u128>(cc::constant_truncate(
                            c, l, cc::type_unsigned(c, ot))) >=
                        static_cast<u128>(cc::constant_truncate(
                            c, r, cc::type_unsigned(c, ot))));
                }
            } break;
            case lex::LEX_TOKEN_EQUAL_EQUAL:
                v->i = cc::constant_truncate(c, l, ot) ==
                       cc::constant_truncate(c, r, ot);
                break;
            case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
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
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR: {
        bool t;

        if (!cc::constant_eval(c, x->a, &a))
            return false;
        if (cc::value_is_weak(c, &a))
            return false;
        if (a.kind == cc::CC_VALUE_INTEGER) {
            t = a.i != 0;
        } else if (a.kind == cc::CC_VALUE_FLOAT ||
                   a.kind == cc::CC_VALUE_BITINT) {
            t = cc::value_is_nonzero(c, &a);
        } else {
            t = true;
        }
        v->kind = cc::CC_VALUE_INTEGER;
        if (a.kind == cc::CC_VALUE_ADDRESS)
            a.ice = false;
        if ((x->op == cc::AST_NODE_LOGICAL_AND && !t) ||
            (x->op == cc::AST_NODE_LOGICAL_OR && t)) {
            v->i = x->op == cc::AST_NODE_LOGICAL_OR;
            v->ice = a.ice;
            return true;
        }
        if (!cc::constant_eval(c, x->b, &b) || cc::value_is_weak(c, &b))
            return false;
        if (b.kind == cc::CC_VALUE_INTEGER) {
            v->i = static_cast<i128>(b.i != 0);
        } else if (b.kind == cc::CC_VALUE_FLOAT ||
                   b.kind == cc::CC_VALUE_BITINT) {
            v->i = static_cast<i128>(cc::value_is_nonzero(c, &b));
        } else {
            v->i = 1;
        }
        v->ice = a.ice && b.ice && b.kind != cc::CC_VALUE_ADDRESS;
        return true;
    }
    case cc::AST_NODE_CONDITIONAL: {
        bool t, ice;

        if (!cc::constant_eval(c, x->a, &a))
            return false;
        if (cc::value_is_weak(c, &a))
            return false;
        if (a.kind == cc::CC_VALUE_INTEGER) {
            t = a.i != 0;
        } else if (a.kind == cc::CC_VALUE_FLOAT ||
                   a.kind == cc::CC_VALUE_BITINT) {
            t = cc::value_is_nonzero(c, &a);
        } else {
            t = true;
        }
        ice = a.ice && a.kind != cc::CC_VALUE_ADDRESS;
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
    case cc::AST_NODE_COMMA:
        if (!cc::constant_eval(c, x->b, v))
            return false;
        v->ice = false;
        return true;
    case cc::AST_NODE_ADDRESS:
        if (AST_NODE(x->a)->op == cc::AST_NODE_LABEL_ADDRESS)
            return cc::constant_eval(c, x->a, v);
        return cc::constant_eval_address(c, x->a, v);
    case cc::AST_NODE_LABEL_ADDRESS:
        v->kind = cc::CC_VALUE_ADDRESS;
        v->label = x->a + 1;
        return true;
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_DEREFERENCE: {
        if (x->op == cc::AST_NODE_INDEX &&
            (cc::constexpr_value(c, n, v) || cc::bit_cast_value(c, n, v)))
            return true;
        /* "abc"[1], *"abc": an element of a string literal folds (clang) */
        const cstr *st;
        size_t sz;
        if (cc::type_is_integer(c, x->ty)) {
            sz = cc::type_size(c, x->ty);
        } else {
            sz = 0;
        }
        int64_t e;

        if (!sz || !cc::constant_eval_address(c, n, &a) ||
            a.kind != cc::CC_VALUE_ADDRESS || !a.str || a.sym || a.label ||
            a.sublabel)
            return false;
        st = &c->strs[a.str - 1];
        if (sz != st->esz || a.i < 0 || a.i % static_cast<i128>(sz) ||
            a.i / static_cast<i128>(sz) >= st->n)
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
        v->kind = cc::CC_VALUE_INTEGER;
        v->i = e;
        v->ice = false;
        return true;
    }
    case cc::AST_NODE_BUILTIN:
        return cc::builtin_fold(c, x, v);
    default:
        return false;
    }
}

/* is n a null pointer constant (C11 6.3.2.3p3, clang: ICE or (void *)ICE) */
CC_PRIVATE bool expression_is_null_pointer_constant(cc::Context *c, uint32_t n)
{
    const cc::node *x = AST_NODE(n);
    cc::Value v;

    if (cc::type_is_integer(c, x->ty))
        return cc::constant_eval(c, n, &v) && v.kind == cc::CC_VALUE_INTEGER &&
               v.ice && v.i == 0;
    if (cc::type_is_pointer(c, x->ty) && x->op == cc::AST_NODE_CAST &&
        (x->aux == cc::AST_CAST_INTEGER_TO_POINTER ||
         x->aux == cc::AST_CAST_NULL_POINTER ||
         x->aux == cc::AST_CAST_POINTER_TO_POINTER)) {
        cc::ast_qualified_type pt = AST_TYPE(c, x->ty)->base;

        if (AST_TYPE_KIND(c, pt) != cc::AST_TYPE_VOID ||
            AST_QUALIFIED_TYPE_QUALIFIERS(pt))
            return false;
        if (x->aux == cc::AST_CAST_POINTER_TO_POINTER)
            return cc::expression_is_null_pointer_constant(c, x->a);
        return cc::constant_eval(c, n, &v) && v.kind == cc::CC_VALUE_INTEGER &&
               v.ice && v.i == 0;
    }
    return false;
}

/* int value of a constant expression (array sizes, widths, cases, enums) */
CC_PRIVATE bool constant_integer(cc::Context *c, uint32_t n, i128 *out)
{
    cc::Value v;

    if (!cc::constant_eval(c, n, &v) || v.kind != cc::CC_VALUE_INTEGER)
        return false;
    *out = v.i;
    return true;
}

} // namespace cc
