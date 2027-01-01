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
        AstNodeKind op = node_at(c, n)->op;
        if (op == AstNodeKind::Label || op == AstNodeKind::Case ||
            op == AstNodeKind::Default || op == AstNodeKind::Goto ||
            op == AstNodeKind::GotoIndirect || op == AstNodeKind::Asm)
            return;
    }
    for (uint32_t i = sym0; i < c->nsym; i++) {
        Sym *s = &c->syms[i];
        if (s->kind == AstSymbolKind::Variable && type_is_pointer(c, s->ty) &&
            s->body &&
            !(s->flags & (AstSymbolFlagGlobal | AstSymbolFlagParameter |
                          AstSymbolFlagAddressTaken | AstSymbolFlagInvalid)) &&
            s->sc != AstStorageClass::Static && !s->asmname &&
            !(ast_type_qualifiers(s->ty) & AstQualifierVolatile))
            s->flags |= AstSymbolFlagObjectSizeInitializer;
    }
    for (uint32_t n = node0; n < c->nnode; n++) {
        const Node *x = node_at(c, n);
        if (x->op == AstNodeKind::Assign ||
            x->op == AstNodeKind::PreIncrement ||
            x->op == AstNodeKind::PreDecrement ||
            x->op == AstNodeKind::PostIncrement ||
            x->op == AstNodeKind::PostDecrement) {
            const Node *a = node_at(c, x->a);
            if (a->op == AstNodeKind::Variable)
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
    case AstNodeKind::Number:
    case AstNodeKind::FloatNumber:
    case AstNodeKind::Zero:
        return eval(c, n, v) && (v->kind == ValueKind::Integer ||
                                 (v->kind == ValueKind::Float && !v->ld));
    case AstNodeKind::Variable:
        return x.a < nsym && stable[x.a] && c->syms[x.a].body < n &&
               function_local_is_constant(c, c->syms[x.a].body, stable, nsym,
                                          depth + 1, budget, v);
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
    case AstNodeKind::Binary: {
        Value a{}, b{};
        if (!function_local_is_constant(c, x.a, stable, nsym, depth + 1, budget,
                                        &a))
            return false;
        if (x.op == AstNodeKind::Binary &&
            !function_local_is_constant(c, x.b, stable, nsym, depth + 1, budget,
                                        &b))
            return false;
        if (a.kind == ValueKind::Integer) {
            x.a = node_integer_new(c, a.i, node_at(c, x.a)->ty, x.loc);
        } else {
            x.a = node_float_new(c, a.f, node_at(c, x.a)->ty, x.loc);
        }
        if (x.op == AstNodeKind::Binary) {
            if (b.kind == ValueKind::Integer) {
                x.b = node_integer_new(c, b.i, node_at(c, x.b)->ty, x.loc);
            } else {
                x.b = node_float_new(c, b.f, node_at(c, x.b)->ty, x.loc);
            }
        }
        uint32_t tmp = node_new(c, x.op, x.ty, x.loc);
        *node_at(c, tmp) = x;
        return eval(c, tmp, v) && (v->kind == ValueKind::Integer ||
                                   (v->kind == ValueKind::Float && !v->ld));
    }
    case AstNodeKind::Call: {
        if (!c->o->fast_math || type_kind(c, x.ty) != AstTypeKind::Double)
            return false;
        uint32_t f = x.a;
        while (node_at(c, f)->op == AstNodeKind::Cast)
            f = node_at(c, f)->a;
        if (node_at(c, f)->op != AstNodeKind::Variable ||
            c->syms[node_at(c, f)->a].kind != AstSymbolKind::Builtin)
            return false;
        const char *name = builtin_name_get(c->syms[node_at(c, f)->a].val);
        bool logarithm = !strcmp(name, "__builtin_log2") && x.c == 1;
        bool power = !strcmp(name, "__builtin_pow") && x.c == 2;
        if (!logarithm && !power)
            return false;
        Value a{}, b{};
        if (!function_local_is_constant(c, c->lists[x.b], stable, nsym,
                                        depth + 1, budget, &a) ||
            a.kind != ValueKind::Float)
            return false;
        union {
            double f;
            uint64_t u;
        } bits = {.f = a.f};
        v->kind = ValueKind::Float;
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
            b.kind != ValueKind::Float || !(b.f >= -1022 && b.f <= 1023) ||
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

/* node x is __builtin_constant_p or __builtin_object_size */
static bool is_question(const Node &x)
{
    return x.op == AstNodeKind::Builtin &&
           (x.builtin_id() == BuiltinId::ConstantP ||
            x.builtin_id() == BuiltinId::ObjectSize ||
            x.builtin_id() == BuiltinId::DynamicObjectSize);
}

/* whether the largest size is asked for, or the least; of an object closest to the address the least is not known of
   the whole one */
enum class Least : uint8_t { No, OfWhole, OfClosest };
static Least question_least(Context *c, const Node &x)
{
    Value v{};
    if (!constant_eval(c, c->lists[x.b + 1], &v) ||
        v.kind != ValueKind::Integer || v.i == 3)
        return Least::OfClosest;
    return v.i == 2 ? Least::OfWhole : Least::No;
}

/* [impl.clang]: whether an answer that is no comes only from the code: of an
   operand without an effect, a number for __builtin_constant_p */
static bool question_is_open(Context *c, const Node &x)
{
    const uint32_t operand = c->lists[x.b];
    const AstQualifiedType t = node_at(c, operand)->ty;
    if (builtin_has_effects(c, operand, true))
        return false;
    if (x.builtin_id() == BuiltinId::ConstantP)
        return (type_is_integer(c, t) || type_is_float(c, t)) &&
               type_size(c, t) <= 8;
    /* (the least of what surrounds the closest object is not known of the whole) */
    return question_least(c, x) != Least::OfClosest;
}

/* __builtin_constant_p and __builtin_object_size in the body whose nodes start
   at node0: what has no answer here has no value from now on */
void function_questions_leave(Context *c, uint32_t node0)
{
    if (!c->o->opt)
        return;
    const uint32_t end = c->nnode;
    for (uint32_t n = node0; n < end; n++) {
        Node *x = node_at(c, n);
        if (!is_question(*x))
            continue;
        const bool is_size = x->builtin_id() != BuiltinId::ConstantP;
        Value v{};
        if (!constant_eval(c, n, &v) || v.kind != ValueKind::Integer)
            continue;
        /* (what an unknown size is) */
        uint64_t unknown = 0;
        if (is_size && question_least(c, *x) == Least::No)
            unknown = UINT64_MAX;
        const bool is_answer = static_cast<uint64_t>(v.i) != unknown;
        if (is_answer || !question_is_open(c, *x))
            continue;
        x->aux = static_cast<uint16_t>(is_size ? BuiltinId::ObjectSizeAsked
                                               : BuiltinId::ConstantAsked);
    }
}

/* ... and in the initializer of a static object, which has its value now */
void initializer_questions_decide(Context *c, uint32_t node0)
{
    const uint32_t end = c->nnode;
    for (uint32_t n = node0; n < end; n++) {
        const Node x = *node_at(c, n);
        Value v{};
        if (!is_question(x) || !constant_eval(c, n, &v) ||
            v.kind != ValueKind::Integer)
            continue;
        *node_at(c, n) = *node_at(c, node_integer_new(c, v.i, x.ty, x.loc));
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
        if (x->op == AstNodeKind::Label || x->op == AstNodeKind::Case ||
            x->op == AstNodeKind::Default || x->op == AstNodeKind::Goto ||
            x->op == AstNodeKind::GotoIndirect || x->op == AstNodeKind::Asm)
            return;
        if ((x->op == AstNodeKind::Builtin &&
             x->builtin_id() == BuiltinId::ConstantP) ||
            (c->o->fast_math && x->op == AstNodeKind::Call))
            query = true;
    }
    if (!query)
        return;
    LocalArray<uint8_t, 1024> stable;
    stable.resize(nsym);
    for (uint32_t i = sym0; i < nsym; i++) {
        const Sym *s = &c->syms[i];
        if (s->kind == AstSymbolKind::Variable &&
            (type_is_integer(c, s->ty) ||
             type_kind(c, s->ty) == AstTypeKind::Double ||
             type_kind(c, s->ty) == AstTypeKind::Float) &&
            s->body &&
            !(s->flags & (AstSymbolFlagGlobal | AstSymbolFlagParameter |
                          AstSymbolFlagAddressTaken | AstSymbolFlagInvalid)) &&
            s->sc != AstStorageClass::Static && !s->asmname &&
            !(ast_type_qualifiers(s->ty) & AstQualifierVolatile) &&
            !(type_at(c, s->ty)->flags & AstTypeFlagAtomic))
            stable[i] = 1;
    }
    for (uint32_t n = node0; n < end; n++) {
        const Node *x = node_at(c, n);
        if (x->op == AstNodeKind::Assign ||
            x->op == AstNodeKind::PreIncrement ||
            x->op == AstNodeKind::PreDecrement ||
            x->op == AstNodeKind::PostIncrement ||
            x->op == AstNodeKind::PostDecrement) {
            const Node *a = node_at(c, x->a);
            if (a->op == AstNodeKind::Variable && a->a < nsym)
                stable[a->a] = 0;
        }
    }
    for (uint32_t n = node0; n < end; n++) {
        Node x = *node_at(c, n);
        bool constant_p = x.op == AstNodeKind::Builtin &&
                          x.builtin_id() == BuiltinId::ConstantP && x.c == 1;
        if (!constant_p && x.op != AstNodeKind::Call)
            continue;
        Value v{};
        unsigned budget = 512;
        uint32_t nn = c->nnode, ni = c->nipool, nf = c->nfpool;
        bool known =
            function_local_is_constant(c, constant_p ? c->lists[x.b] : n,
                                       stable.data(), nsym, 0, &budget, &v);
        /* All scratch expressions/pool entries are private to this query. */
        c->nnode = nn;
        c->nipool = ni;
        c->nfpool = nf;
        if (!known)
            continue;
        uint32_t folded = constant_p ? node_integer_new(c, 1, x.ty, x.loc)
                                     : node_float_new(c, v.f, x.ty, x.loc);
        *node_at(c, n) = *node_at(c, folded);
    }
}

} // namespace cc

} // extern "C++"
