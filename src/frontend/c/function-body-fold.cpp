/* vcc front end: constants and object sizes folded in a function body */
#include "cc-internal.h"

namespace cc
{

/* A deliberately conservative provenance pass, only for functions that ask
   about object sizes. An unaliased automatic pointer never assigned after its
   initializer has the initializer's bound. Labels/cases can bypass an
   initializer; assembly can write operands without an AST_NODE_ASSIGN node. Leave
   those functions unknown until a full control-flow analysis handles them. */
CC_PRIVATE void function_object_size_locals(cc::Context *c, uint32_t sym0,
                                            uint32_t node0)
{
    for (uint32_t n = node0; n < c->nnode; n++) {
        int op = AST_NODE(n)->op;
        if (op == cc::AST_NODE_LABEL || op == cc::AST_NODE_CASE ||
            op == cc::AST_NODE_DEFAULT || op == cc::AST_NODE_GOTO ||
            op == cc::AST_NODE_GOTO_INDIRECT || op == cc::AST_NODE_ASM)
            return;
    }
    for (uint32_t i = sym0; i < c->nsym; i++) {
        cc::sym *s = &c->syms[i];
        if (s->kind == cc::AST_SYMBOL_VARIABLE &&
            cc::type_is_pointer(c, s->ty) && s->body &&
            !(s->flags &
              (cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_PARAMETER |
               cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN |
               cc::AST_SYMBOL_FLAG_INVALID)) &&
            s->sc != cc::AST_STORAGE_STATIC && !s->asmname &&
            !(AST_QUALIFIED_TYPE_QUALIFIERS(s->ty) &
              cc::AST_QUALIFIER_VOLATILE))
            s->flags |= cc::AST_SYMBOL_FLAG_OBJECT_SIZE_INITIALIZER;
    }
    for (uint32_t n = node0; n < c->nnode; n++) {
        const cc::node *x = AST_NODE(n);
        if (x->op == cc::AST_NODE_ASSIGN ||
            x->op == cc::AST_NODE_PRE_INCREMENT ||
            x->op == cc::AST_NODE_PRE_DECREMENT ||
            x->op == cc::AST_NODE_POST_INCREMENT ||
            x->op == cc::AST_NODE_POST_DECREMENT) {
            const cc::node *a = AST_NODE(x->a);
            if (a->op == cc::AST_NODE_VARIABLE)
                c->syms[a->a].flags &= static_cast<uint32_t>(
                    ~cc::AST_SYMBOL_FLAG_OBJECT_SIZE_INITIALIZER);
        }
    }
}

/* Post-body folding deliberately uses a separate evaluator: immutable automatic
   objects are optimization facts, never C integer/initializer constants. No
   shared evaluator state or symbol qualifiers are changed. */
static bool function_local_is_constant(cc::Context *c, uint32_t n,
                                       const uint8_t *stable, uint32_t nsym,
                                       unsigned depth, unsigned *budget,
                                       cc::Value *v)
{
    if (!n || depth > 64 || !*budget)
        return false;
    --*budget;
    cc::node x = *AST_NODE(n);
    if ((AST_QUALIFIED_TYPE_QUALIFIERS(x.ty) & cc::AST_QUALIFIER_VOLATILE) ||
        (AST_TYPE(c, x.ty)->flags & cc::AST_TYPE_FLAG_ATOMIC))
        return false;
    switch (x.op) {
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_FLOAT_NUMBER:
    case cc::AST_NODE_ZERO:
        return cc::eval(c, n, v) && (v->kind == cc::CC_VALUE_INTEGER ||
                                     (v->kind == cc::CC_VALUE_FLOAT && !v->ld));
    case cc::AST_NODE_VARIABLE:
        return x.a < nsym && stable[x.a] && c->syms[x.a].body < n &&
               cc::function_local_is_constant(c, c->syms[x.a].body, stable,
                                              nsym, depth + 1, budget, v);
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_BINARY: {
        cc::Value a = {.kind = 0}, b = {.kind = 0};
        if (!cc::function_local_is_constant(c, x.a, stable, nsym, depth + 1,
                                            budget, &a))
            return false;
        if (x.op == cc::AST_NODE_BINARY &&
            !cc::function_local_is_constant(c, x.b, stable, nsym, depth + 1,
                                            budget, &b))
            return false;
        if (a.kind == cc::CC_VALUE_INTEGER) {
            x.a = cc::node_integer_new(c, a.i, AST_NODE(x.a)->ty, x.loc);
        } else {
            x.a = cc::node_float_new(c, a.f, AST_NODE(x.a)->ty, x.loc);
        }
        if (x.op == cc::AST_NODE_BINARY) {
            if (b.kind == cc::CC_VALUE_INTEGER) {
                x.b = cc::node_integer_new(c, b.i, AST_NODE(x.b)->ty, x.loc);
            } else {
                x.b = cc::node_float_new(c, b.f, AST_NODE(x.b)->ty, x.loc);
            }
        }
        uint32_t tmp = cc::node_new(c, x.op, x.ty, x.loc);
        *AST_NODE(tmp) = x;
        return cc::eval(c, tmp, v) &&
               (v->kind == cc::CC_VALUE_INTEGER ||
                (v->kind == cc::CC_VALUE_FLOAT && !v->ld));
    }
    case cc::AST_NODE_CALL: {
        if (!c->o->fast_math || AST_TYPE_KIND(c, x.ty) != cc::AST_TYPE_DOUBLE)
            return false;
        uint32_t f = x.a;
        while (AST_NODE(f)->op == cc::AST_NODE_CAST)
            f = AST_NODE(f)->a;
        if (AST_NODE(f)->op != cc::AST_NODE_VARIABLE ||
            c->syms[AST_NODE(f)->a].kind != cc::AST_SYMBOL_BUILTIN)
            return false;
        const char *name = cc::builtin_name_get(c->syms[AST_NODE(f)->a].val);
        bool logarithm = !strcmp(name, "__builtin_log2") && x.c == 1;
        bool power = !strcmp(name, "__builtin_pow") && x.c == 2;
        if (!logarithm && !power)
            return false;
        cc::Value a = {.kind = 0}, b = {.kind = 0};
        if (!cc::function_local_is_constant(c, c->lists[x.b], stable, nsym,
                                            depth + 1, budget, &a) ||
            a.kind != cc::CC_VALUE_FLOAT)
            return false;
        union {
            double f;
            uint64_t u;
        } bits = {.f = a.f};
        v->kind = cc::CC_VALUE_FLOAT;
        v->ld = false;
        v->ice = false;
        if (logarithm) {
            /* Exact normal powers of two: no rounding, errno, or host libm. */
            auto exponent = static_cast<unsigned>(bits.u >> 52);
            if ((bits.u & ((UINT64_C(1) << 52) - 1)) || exponent == 0 ||
                exponent >= 2047)
                return false;
            v->f = static_cast<double>(static_cast<int>(exponent) - 1023);
            return true;
        }
        if (a.f != 2.0 ||
            !cc::function_local_is_constant(c, c->lists[x.b + 1], stable, nsym,
                                            depth + 1, budget, &b) ||
            b.kind != cc::CC_VALUE_FLOAT || !(b.f >= -1022 && b.f <= 1023) ||
            b.f != static_cast<int>(b.f))
            return false;
        bits.u = static_cast<uint64_t>(static_cast<int>(b.f) + 1023) << 52;
        v->f = bits.f;
        return true;
    }
    default:
        return false;
    }
}

CC_PRIVATE void function_body_fold(cc::Context *c, uint32_t sym0,
                                   uint32_t node0)
{
    if (!c->o->opt)
        return;
    uint32_t end = c->nnode, nsym = c->nsym;
    bool query = false;
    for (uint32_t n = node0; n < end; n++) {
        const cc::node *x = AST_NODE(n);
        /* Such edges can bypass initializers; asm can hide writes. */
        if (x->op == cc::AST_NODE_LABEL || x->op == cc::AST_NODE_CASE ||
            x->op == cc::AST_NODE_DEFAULT || x->op == cc::AST_NODE_GOTO ||
            x->op == cc::AST_NODE_GOTO_INDIRECT || x->op == cc::AST_NODE_ASM)
            return;
        if ((x->op == cc::AST_NODE_BUILTIN &&
             x->aux == cc::CC_BUILTIN_CONSTANT_P) ||
            (c->o->fast_math && x->op == cc::AST_NODE_CALL))
            query = true;
    }
    if (!query)
        return;
    auto *stable = static_cast<uint8_t *>(calloc(nsym, 1));
    if (!stable)
        return;
    for (uint32_t i = sym0; i < nsym; i++) {
        const cc::sym *s = &c->syms[i];
        if (s->kind == cc::AST_SYMBOL_VARIABLE &&
            (cc::type_is_integer(c, s->ty) ||
             AST_TYPE_KIND(c, s->ty) == cc::AST_TYPE_DOUBLE ||
             AST_TYPE_KIND(c, s->ty) == cc::AST_TYPE_FLOAT) &&
            s->body &&
            !(s->flags &
              (cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_PARAMETER |
               cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN |
               cc::AST_SYMBOL_FLAG_INVALID)) &&
            s->sc != cc::AST_STORAGE_STATIC && !s->asmname &&
            !(AST_QUALIFIED_TYPE_QUALIFIERS(s->ty) &
              cc::AST_QUALIFIER_VOLATILE) &&
            !(AST_TYPE(c, s->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC))
            stable[i] = 1;
    }
    for (uint32_t n = node0; n < end; n++) {
        const cc::node *x = AST_NODE(n);
        if (x->op == cc::AST_NODE_ASSIGN ||
            x->op == cc::AST_NODE_PRE_INCREMENT ||
            x->op == cc::AST_NODE_PRE_DECREMENT ||
            x->op == cc::AST_NODE_POST_INCREMENT ||
            x->op == cc::AST_NODE_POST_DECREMENT) {
            const cc::node *a = AST_NODE(x->a);
            if (a->op == cc::AST_NODE_VARIABLE && a->a < nsym)
                stable[a->a] = 0;
        }
    }
    for (uint32_t n = node0; n < end; n++) {
        cc::node x = *AST_NODE(n);
        bool constant_p = x.op == cc::AST_NODE_BUILTIN &&
                          x.aux == cc::CC_BUILTIN_CONSTANT_P && x.c == 1;
        if (!constant_p && x.op != cc::AST_NODE_CALL)
            continue;
        cc::Value v = {.kind = 0};
        unsigned budget = 512;
        uint32_t nn = c->nnode, ni = c->nipool, nf = c->nfpool;
        uint32_t selected;
        if (constant_p) {
            selected = c->lists[x.b];
        } else {
            selected = n;
        }
        bool known = cc::function_local_is_constant(c, selected, stable, nsym,
                                                    0, &budget, &v);
        /* All scratch expressions/pool entries are private to this query. */
        c->nnode = nn;
        c->nipool = ni;
        c->nfpool = nf;
        if (!known)
            continue;
        uint32_t folded;
        if (constant_p) {
            folded = cc::node_integer_new(c, 1, x.ty, x.loc);
        } else {
            folded = cc::node_float_new(c, v.f, x.ty, x.loc);
        }
        *AST_NODE(n) = *AST_NODE(folded);
    }
    free(stable);
}

} // namespace cc
