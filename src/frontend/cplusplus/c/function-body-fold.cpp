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
void function_object_size_locals(Context *c, uint32_t sym0, uint32_t node0)
{
    for (uint32_t n = node0; n < c->nnode; n++) {
        int op = node_at(c, n)->op;
        if (op == AstNodeLabel || op == AstNodeCase || op == AstNodeDefault ||
            op == AstNodeGoto || op == AstNodeGotoIndirect || op == AstNodeAsm)
            return;
    }
    for (uint32_t i = sym0; i < c->nsym; i++) {
        Sym *s = &c->syms[i];
        if (s->kind == AstSymbolVariable && type_is_pointer(c, s->ty) &&
            s->body &&
            !(s->flags & (AstSymbolFlagGlobal | AstSymbolFlagParameter |
                          AstSymbolFlagAddressTaken | AstSymbolFlagInvalid)) &&
            s->sc != AstStorageStatic && !s->asmname &&
            !(ast_type_qualifiers(s->ty) & AstQualifierVolatile))
            s->flags |= AstSymbolFlagObjectSizeInitializer;
    }
    for (uint32_t n = node0; n < c->nnode; n++) {
        const Node *x = node_at(c, n);
        if (x->op == AstNodeAssign || x->op == AstNodePreIncrement ||
            x->op == AstNodePreDecrement || x->op == AstNodePostIncrement ||
            x->op == AstNodePostDecrement) {
            const Node *a = node_at(c, x->a);
            if (a->op == AstNodeVariable)
                c->syms[a->a].flags &=
                    static_cast<uint32_t>(~AstSymbolFlagObjectSizeInitializer);
        }
    }
}

/* Post-body folding deliberately uses a separate evaluator: immutable automatic
   objects are optimization facts, never C integer/initializer constants. No
   shared evaluator state or symbol qualifiers are changed. */
static bool function_local_is_constant(Context *c, uint32_t n,
                                       const uint8_t *stable, uint32_t nsym,
                                       unsigned depth, unsigned *budget,
                                       Value *v)
{
    if (!n || depth > 64 || !*budget)
        return false;
    --*budget;
    Node x = *node_at(c, n);
    if ((ast_type_qualifiers(x.ty) & AstQualifierVolatile) ||
        (type_at(c, x.ty)->flags & AstTypeFlagAtomic))
        return false;
    switch (x.op) {
    case AstNodeNumber:
    case AstNodeFloatNumber:
    case AstNodeZero:
        return eval(c, n, v) && (v->kind == CcValueInteger ||
                                 (v->kind == CcValueFloat && !v->ld));
    case AstNodeVariable:
        return x.a < nsym && stable[x.a] && c->syms[x.a].body < n &&
               function_local_is_constant(c, c->syms[x.a].body, stable, nsym,
                                          depth + 1, budget, v);
    case AstNodeCast:
    case AstNodeUnary:
    case AstNodeBinary: {
        Value a = {.kind = 0}, b = {.kind = 0};
        if (!function_local_is_constant(c, x.a, stable, nsym, depth + 1, budget,
                                        &a))
            return false;
        if (x.op == AstNodeBinary &&
            !function_local_is_constant(c, x.b, stable, nsym, depth + 1, budget,
                                        &b))
            return false;
        if (a.kind == CcValueInteger) {
            x.a = node_integer_new(c, a.i, node_at(c, x.a)->ty, x.loc);
        } else {
            x.a = node_float_new(c, a.f, node_at(c, x.a)->ty, x.loc);
        }
        if (x.op == AstNodeBinary) {
            if (b.kind == CcValueInteger) {
                x.b = node_integer_new(c, b.i, node_at(c, x.b)->ty, x.loc);
            } else {
                x.b = node_float_new(c, b.f, node_at(c, x.b)->ty, x.loc);
            }
        }
        uint32_t tmp = node_new(c, x.op, x.ty, x.loc);
        *node_at(c, tmp) = x;
        return eval(c, tmp, v) && (v->kind == CcValueInteger ||
                                   (v->kind == CcValueFloat && !v->ld));
    }
    case AstNodeCall: {
        if (!c->o->fast_math || type_kind(c, x.ty) != AstTypeDouble)
            return false;
        uint32_t f = x.a;
        while (node_at(c, f)->op == AstNodeCast)
            f = node_at(c, f)->a;
        if (node_at(c, f)->op != AstNodeVariable ||
            c->syms[node_at(c, f)->a].kind != AstSymbolBuiltin)
            return false;
        const char *name = builtin_name_get(c->syms[node_at(c, f)->a].val);
        bool logarithm = !strcmp(name, "__builtin_log2") && x.c == 1;
        bool power = !strcmp(name, "__builtin_pow") && x.c == 2;
        if (!logarithm && !power)
            return false;
        Value a = {.kind = 0}, b = {.kind = 0};
        if (!function_local_is_constant(c, c->lists[x.b], stable, nsym,
                                        depth + 1, budget, &a) ||
            a.kind != CcValueFloat)
            return false;
        union {
            double f;
            uint64_t u;
        } bits = {.f = a.f};
        v->kind = CcValueFloat;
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
            !function_local_is_constant(c, c->lists[x.b + 1], stable, nsym,
                                        depth + 1, budget, &b) ||
            b.kind != CcValueFloat || !(b.f >= -1022 && b.f <= 1023) ||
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

void function_body_fold(Context *c, uint32_t sym0, uint32_t node0)
{
    if (!c->o->opt)
        return;
    uint32_t end = c->nnode, nsym = c->nsym;
    bool query = false;
    for (uint32_t n = node0; n < end; n++) {
        const Node *x = node_at(c, n);
        /* Such edges can bypass initializers; asm can hide writes. */
        if (x->op == AstNodeLabel || x->op == AstNodeCase ||
            x->op == AstNodeDefault || x->op == AstNodeGoto ||
            x->op == AstNodeGotoIndirect || x->op == AstNodeAsm)
            return;
        if ((x->op == AstNodeBuiltin && x->aux == CcBuiltinConstantP) ||
            (c->o->fast_math && x->op == AstNodeCall))
            query = true;
    }
    if (!query)
        return;
    auto *stable = static_cast<uint8_t *>(calloc(nsym, 1));
    if (!stable)
        return;
    for (uint32_t i = sym0; i < nsym; i++) {
        const Sym *s = &c->syms[i];
        if (s->kind == AstSymbolVariable &&
            (type_is_integer(c, s->ty) ||
             type_kind(c, s->ty) == AstTypeDouble ||
             type_kind(c, s->ty) == AstTypeFloat) &&
            s->body &&
            !(s->flags & (AstSymbolFlagGlobal | AstSymbolFlagParameter |
                          AstSymbolFlagAddressTaken | AstSymbolFlagInvalid)) &&
            s->sc != AstStorageStatic && !s->asmname &&
            !(ast_type_qualifiers(s->ty) & AstQualifierVolatile) &&
            !(type_at(c, s->ty)->flags & AstTypeFlagAtomic))
            stable[i] = 1;
    }
    for (uint32_t n = node0; n < end; n++) {
        const Node *x = node_at(c, n);
        if (x->op == AstNodeAssign || x->op == AstNodePreIncrement ||
            x->op == AstNodePreDecrement || x->op == AstNodePostIncrement ||
            x->op == AstNodePostDecrement) {
            const Node *a = node_at(c, x->a);
            if (a->op == AstNodeVariable && a->a < nsym)
                stable[a->a] = 0;
        }
    }
    for (uint32_t n = node0; n < end; n++) {
        Node x = *node_at(c, n);
        bool constant_p =
            x.op == AstNodeBuiltin && x.aux == CcBuiltinConstantP && x.c == 1;
        if (!constant_p && x.op != AstNodeCall)
            continue;
        Value v = {.kind = 0};
        unsigned budget = 512;
        uint32_t nn = c->nnode, ni = c->nipool, nf = c->nfpool;
        uint32_t selected = 0;
        if (constant_p) {
            selected = c->lists[x.b];
        } else {
            selected = n;
        }
        bool known = function_local_is_constant(c, selected, stable, nsym, 0,
                                                &budget, &v);
        /* All scratch expressions/pool entries are private to this query. */
        c->nnode = nn;
        c->nipool = ni;
        c->nfpool = nf;
        if (!known)
            continue;
        uint32_t folded = 0;
        if (constant_p) {
            folded = node_integer_new(c, 1, x.ty, x.loc);
        } else {
            folded = node_float_new(c, v.f, x.ty, x.loc);
        }
        *node_at(c, n) = *node_at(c, folded);
    }
    free(stable);
}

} // namespace cc

} // extern "C++"
