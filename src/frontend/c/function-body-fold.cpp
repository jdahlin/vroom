/* vcc front end: constants and object sizes folded in a function body */
module;

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* A deliberately conservative provenance pass, only for functions that ask
   about object sizes. An unaliased automatic pointer never assigned after its
   initializer has the initializer's bound. Labels/cases can bypass an
   initializer; assembly can write operands without an AST_NODE_ASSIGN node. Leave
   those functions unknown until a full control-flow analysis handles them. */
void function_object_size_locals(cc::Context *c, uint32_t sym0, uint32_t node0)
{
    for (uint32_t n = node0; n < c->nnode; n++) {
        int op = cc::node_at(c, n)->op;
        if (op == cc::AstNodeLabel || op == cc::AstNodeCase ||
            op == cc::AstNodeDefault || op == cc::AstNodeGoto ||
            op == cc::AstNodeGotoIndirect || op == cc::AstNodeAsm)
            return;
    }
    for (uint32_t i = sym0; i < c->nsym; i++) {
        cc::Sym *s = &c->syms[i];
        if (s->kind == cc::AstSymbolVariable && cc::type_is_pointer(c, s->ty) &&
            s->body &&
            !(s->flags &
              (cc::AstSymbolFlagGlobal | cc::AstSymbolFlagParameter |
               cc::AstSymbolFlagAddressTaken | cc::AstSymbolFlagInvalid)) &&
            s->sc != cc::AstStorageStatic && !s->asmname &&
            !(cc::ast_type_qualifiers(s->ty) & cc::AstQualifierVolatile))
            s->flags |= cc::AstSymbolFlagObjectSizeInitializer;
    }
    for (uint32_t n = node0; n < c->nnode; n++) {
        const cc::Node *x = cc::node_at(c, n);
        if (x->op == cc::AstNodeAssign || x->op == cc::AstNodePreIncrement ||
            x->op == cc::AstNodePreDecrement ||
            x->op == cc::AstNodePostIncrement ||
            x->op == cc::AstNodePostDecrement) {
            const cc::Node *a = cc::node_at(c, x->a);
            if (a->op == cc::AstNodeVariable)
                c->syms[a->a].flags &= static_cast<uint32_t>(
                    ~cc::AstSymbolFlagObjectSizeInitializer);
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
    cc::Node x = *cc::node_at(c, n);
    if ((cc::ast_type_qualifiers(x.ty) & cc::AstQualifierVolatile) ||
        (cc::type_at(c, x.ty)->flags & cc::AstTypeFlagAtomic))
        return false;
    switch (x.op) {
    case cc::AstNodeNumber:
    case cc::AstNodeFloatNumber:
    case cc::AstNodeZero:
        return cc::eval(c, n, v) && (v->kind == cc::CcValueInteger ||
                                     (v->kind == cc::CcValueFloat && !v->ld));
    case cc::AstNodeVariable:
        return x.a < nsym && stable[x.a] && c->syms[x.a].body < n &&
               cc::function_local_is_constant(c, c->syms[x.a].body, stable,
                                              nsym, depth + 1, budget, v);
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
    case cc::AstNodeBinary: {
        cc::Value a = {.kind = 0}, b = {.kind = 0};
        if (!cc::function_local_is_constant(c, x.a, stable, nsym, depth + 1,
                                            budget, &a))
            return false;
        if (x.op == cc::AstNodeBinary &&
            !cc::function_local_is_constant(c, x.b, stable, nsym, depth + 1,
                                            budget, &b))
            return false;
        if (a.kind == cc::CcValueInteger) {
            x.a = cc::node_integer_new(c, a.i, cc::node_at(c, x.a)->ty, x.loc);
        } else {
            x.a = cc::node_float_new(c, a.f, cc::node_at(c, x.a)->ty, x.loc);
        }
        if (x.op == cc::AstNodeBinary) {
            if (b.kind == cc::CcValueInteger) {
                x.b = cc::node_integer_new(c, b.i, cc::node_at(c, x.b)->ty,
                                           x.loc);
            } else {
                x.b =
                    cc::node_float_new(c, b.f, cc::node_at(c, x.b)->ty, x.loc);
            }
        }
        uint32_t tmp = cc::node_new(c, x.op, x.ty, x.loc);
        *cc::node_at(c, tmp) = x;
        return cc::eval(c, tmp, v) && (v->kind == cc::CcValueInteger ||
                                       (v->kind == cc::CcValueFloat && !v->ld));
    }
    case cc::AstNodeCall: {
        if (!c->o->fast_math || cc::type_kind(c, x.ty) != cc::AstTypeDouble)
            return false;
        uint32_t f = x.a;
        while (cc::node_at(c, f)->op == cc::AstNodeCast)
            f = cc::node_at(c, f)->a;
        if (cc::node_at(c, f)->op != cc::AstNodeVariable ||
            c->syms[cc::node_at(c, f)->a].kind != cc::AstSymbolBuiltin)
            return false;
        const char *name =
            cc::builtin_name_get(c->syms[cc::node_at(c, f)->a].val);
        bool logarithm = !strcmp(name, "__builtin_log2") && x.c == 1;
        bool power = !strcmp(name, "__builtin_pow") && x.c == 2;
        if (!logarithm && !power)
            return false;
        cc::Value a = {.kind = 0}, b = {.kind = 0};
        if (!cc::function_local_is_constant(c, c->lists[x.b], stable, nsym,
                                            depth + 1, budget, &a) ||
            a.kind != cc::CcValueFloat)
            return false;
        union {
            double f;
            uint64_t u;
        } bits = {.f = a.f};
        v->kind = cc::CcValueFloat;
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
            b.kind != cc::CcValueFloat || !(b.f >= -1022 && b.f <= 1023) ||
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

void function_body_fold(cc::Context *c, uint32_t sym0, uint32_t node0)
{
    if (!c->o->opt)
        return;
    uint32_t end = c->nnode, nsym = c->nsym;
    bool query = false;
    for (uint32_t n = node0; n < end; n++) {
        const cc::Node *x = cc::node_at(c, n);
        /* Such edges can bypass initializers; asm can hide writes. */
        if (x->op == cc::AstNodeLabel || x->op == cc::AstNodeCase ||
            x->op == cc::AstNodeDefault || x->op == cc::AstNodeGoto ||
            x->op == cc::AstNodeGotoIndirect || x->op == cc::AstNodeAsm)
            return;
        if ((x->op == cc::AstNodeBuiltin && x->aux == cc::CcBuiltinConstantP) ||
            (c->o->fast_math && x->op == cc::AstNodeCall))
            query = true;
    }
    if (!query)
        return;
    auto *stable = static_cast<uint8_t *>(calloc(nsym, 1));
    if (!stable)
        return;
    for (uint32_t i = sym0; i < nsym; i++) {
        const cc::Sym *s = &c->syms[i];
        if (s->kind == cc::AstSymbolVariable &&
            (cc::type_is_integer(c, s->ty) ||
             cc::type_kind(c, s->ty) == cc::AstTypeDouble ||
             cc::type_kind(c, s->ty) == cc::AstTypeFloat) &&
            s->body &&
            !(s->flags &
              (cc::AstSymbolFlagGlobal | cc::AstSymbolFlagParameter |
               cc::AstSymbolFlagAddressTaken | cc::AstSymbolFlagInvalid)) &&
            s->sc != cc::AstStorageStatic && !s->asmname &&
            !(cc::ast_type_qualifiers(s->ty) & cc::AstQualifierVolatile) &&
            !(cc::type_at(c, s->ty)->flags & cc::AstTypeFlagAtomic))
            stable[i] = 1;
    }
    for (uint32_t n = node0; n < end; n++) {
        const cc::Node *x = cc::node_at(c, n);
        if (x->op == cc::AstNodeAssign || x->op == cc::AstNodePreIncrement ||
            x->op == cc::AstNodePreDecrement ||
            x->op == cc::AstNodePostIncrement ||
            x->op == cc::AstNodePostDecrement) {
            const cc::Node *a = cc::node_at(c, x->a);
            if (a->op == cc::AstNodeVariable && a->a < nsym)
                stable[a->a] = 0;
        }
    }
    for (uint32_t n = node0; n < end; n++) {
        cc::Node x = *cc::node_at(c, n);
        bool constant_p = x.op == cc::AstNodeBuiltin &&
                          x.aux == cc::CcBuiltinConstantP && x.c == 1;
        if (!constant_p && x.op != cc::AstNodeCall)
            continue;
        cc::Value v = {.kind = 0};
        unsigned budget = 512;
        uint32_t nn = c->nnode, ni = c->nipool, nf = c->nfpool;
        uint32_t selected = 0;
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
        uint32_t folded = 0;
        if (constant_p) {
            folded = cc::node_integer_new(c, 1, x.ty, x.loc);
        } else {
            folded = cc::node_float_new(c, v.f, x.ty, x.loc);
        }
        *cc::node_at(c, n) = *cc::node_at(c, folded);
    }
    free(stable);
}

} // namespace cc

} // extern "C++"
