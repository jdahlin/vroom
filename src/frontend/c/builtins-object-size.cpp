/* vcc front end: the __builtin_object_size analysis; see builtin-table.c for where a builtin's other facts live */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* Object-size queries never evaluate their pointer operand. Track an address's
   enclosing allocation and nearest subobject independently, so modes 0/2 and
   1/3 retain their distinct bounds through casts and pointer arithmetic. */
static uint64_t builtin_object_size_initializer_extent(cc::Context *c,
                                                       cc::AstQualifiedType ty,
                                                       uint32_t init,
                                                       unsigned depth)
{
    uint64_t size = cc::type_size(c, ty);
    if (!init || depth > 64)
        return size;
    const cc::Node *x = cc::node_at(c, init);
    if (cc::type_is_array(c, ty) && x->op == cc::AstNodeString) {
        const Cstr *s = &c->strs[x->a];
        uint64_t n = static_cast<uint64_t>(s->n) * s->esz;
        if ((cc::type_at(c, ty)->flags & cc::AstTypeFlagIncomplete) &&
            n > size) {
            return n;
        }
        return size;
    }
    if (x->op != cc::AstNodeInitializer)
        return size;
    const uint32_t *v = &c->lists[x->b];
    if (x->aux == 1) {
        if (!(cc::type_at(c, ty)->flags & cc::AstTypeFlagIncomplete))
            return size;
        uint64_t es = cc::type_size(c, cc::type_at(c, ty)->base);
        for (uint32_t i = 0; i < x->c; i++) {
            uint64_t end = (static_cast<uint64_t>(v[3 * i + 1]) + 1) * es;
            common::keep_max(size, end);
        }
    } else if (cc::type_is_record(c, ty)) {
        const cc::Tag *r = &c->types.tags[cc::type_at(c, ty)->aux];
        for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
            const cc::Field *f = &r->f[i];
            if (!v[i] || f->bitfield || (x->aux == 2 && i != x->a))
                continue;
            uint64_t end =
                f->off / 8 + cc::builtin_object_size_initializer_extent(
                                 c, f->ty, v[i], depth + 1);
            common::keep_max(size, end);
        }
    }
    return size;
}

/* Only the last array member can use the historical struct-hack bound. */
static bool builtin_object_size_is_flexible_member(cc::Context *c,
                                                   const cc::Node *x)
{
    cc::AstQualifiedType t = cc::node_member_field(c, x)->ty;
    if (!cc::type_is_array(c, t) || x->c + 1 != c->types.tags[x->b].nfield)
        return false;
    if (cc::type_at(c, t)->flags & cc::AstTypeFlagIncomplete)
        return true;
    uint64_t n = cc::type_array_length(c, t);
    return c->o->strict_flex_arrays == 0 ||
           (c->o->strict_flex_arrays == 1 && n <= 1) ||
           (c->o->strict_flex_arrays == 2 && n == 0);
}

static bool builtin_object_size_lvalue_bound(cc::Context *c, uint32_t n,
                                             cc::ObjectBound *b, unsigned depth,
                                             unsigned mode)
{
    if (!n || depth > 64)
        return false;
    const cc::Node *x = cc::node_at(c, n);
    cc::Value index{};
    switch (x->op) {
    case cc::AstNodeVariable:
    case cc::AstNodeCompoundLiteral: {
        uint32_t selected = 0;
        if (x->op == cc::AstNodeVariable) {
            selected = x->a;
        } else {
            selected = x->b;
        }
        const cc::Sym *s = &c->syms[selected];
        if (s->kind != cc::AstSymbolVariable ||
            (cc::type_is_array(c, s->ty) &&
             ((cc::type_at(c, s->ty)->flags & cc::AstTypeFlagVla) ||
              ((cc::type_at(c, s->ty)->flags & cc::AstTypeFlagIncomplete) &&
               !s->body))))
            return false;
        *b = VCC_LITERAL(cc::ObjectBound,
                         .whole = cc::builtin_object_size_initializer_extent(
                             c, s->ty, s->body, 0),
                         .storage = s->ty);
        b->sub = b->whole;
        return true;
    }
    case cc::AstNodeString:
        *b = VCC_LITERAL(cc::ObjectBound, .whole = (uint64_t)c->strs[x->a].n *
                                                   c->strs[x->a].esz);
        b->sub = b->whole;
        return true;
    case cc::AstNodeMember: {
        const cc::Field *f = cc::node_member_field(c, x);
        if (f->bitfield)
            return false;
        bool flexible = cc::builtin_object_size_is_flexible_member(c, x);
        if (!cc::builtin_object_size_lvalue_bound(c, x->a, b, depth + 1,
                                                  mode)) {
            /* The array's declared subobject bound is independent of the
			   unknown enclosing allocation. Do not invent a whole bound. */
            if (!cc::type_is_array(c, f->ty) ||
                (cc::type_at(c, f->ty)->flags & cc::AstTypeFlagIncomplete) ||
                (flexible && mode != 3))
                return false;
            *b = VCC_LITERAL(cc::ObjectBound, .whole = -1,
                             .sub = cc::type_size(c, f->ty), .storage = f->ty);
            return true;
        }
        b->offset += f->off / 8;
        /* Clang treats a trailing array as extending through its enclosing
		   allocation, even when a fixed bound is written (the struct hack).
		   A nested record's endpoint was retained by the enclosing member. */
        /* A declared record object (including an element of a declared
		   array) does not give its trailing member the record's padding.
		   Raw allocations/reinterpreted storage still permit the struct hack. */
        if (mode == 3 || !flexible ||
            (b->storage &&
             !(cc::type_at(c, f->ty)->flags & cc::AstTypeFlagIncomplete)))
            b->sub = b->offset + cc::type_size(c, f->ty);
        b->storage = f->ty;
        return true;
    }
    case cc::AstNodeIndex:
        if (!cc::builtin_object_size_pointer_bound(c, x->a, b, depth + 1,
                                                   mode) ||
            !cc::constant_eval(c, x->b, &index) ||
            index.kind != cc::CcValueInteger)
            return false;
        b->offset +=
            index.i * cc::pointer_element_size(c, cc::node_at(c, x->a)->ty);
        if (cc::type_is_record(c, x->ty) && b->storage &&
            (cc::ast_type_unqualified(b->storage) ==
                 cc::ast_type_unqualified(x->ty) ||
             (cc::type_is_array(c, b->storage) &&
              cc::ast_type_unqualified(cc::type_at(c, b->storage)->base) ==
                  cc::ast_type_unqualified(x->ty))))
            b->sub = b->offset + cc::type_size(c, x->ty);
        if (b->storage && cc::type_is_array(c, b->storage))
            b->storage = cc::type_at(c, b->storage)->base;
        return true;
    case cc::AstNodeDereference:
        return cc::builtin_object_size_pointer_bound(c, x->a, b, depth + 1,
                                                     mode);
    default:
        return false;
    }
}

bool builtin_object_size_pointer_bound(cc::Context *c, uint32_t n,
                                       cc::ObjectBound *b, unsigned depth,
                                       unsigned mode)
{
    if (!n || depth > 64)
        return false;
    const cc::Node *x = cc::node_at(c, n);
    cc::Value index{};
    if (x->op == cc::AstNodeVariable &&
        (c->syms[x->a].flags & cc::AstSymbolFlagObjectSizeInitializer))
        return cc::builtin_object_size_pointer_bound(c, c->syms[x->a].body, b,
                                                     depth + 1, mode);
    if (x->op == cc::AstNodeCall && !c->o->no_builtin) {
        uint32_t callee = x->a;
        while (cc::node_at(c, callee)->op == cc::AstNodeCast ||
               cc::node_at(c, callee)->op == cc::AstNodeAddress)
            callee = cc::node_at(c, callee)->a;
        if (cc::node_at(c, callee)->op != cc::AstNodeVariable)
            return false;
        const cc::Sym *s = &c->syms[cc::node_at(c, callee)->a];
        if (s->kind != cc::AstSymbolFunction ||
            !(s->flags & cc::AstSymbolFlagGlobal) ||
            s->sc == cc::AstStorageStatic || s->asmname ||
            cc::library_builtin_is_disabled(
                c->o, cc::identifier_string(s->name),
                static_cast<size_t>(cc::identifier_length(s->name))))
            return false;
        const char *name = cc::identifier_string(s->name);
        uint32_t ai = 0;
        bool multiply = false;
        if (cc::identifier_length(s->name) == 6 && !memcmp(name, "malloc", 6)) {
        } else if (cc::identifier_length(s->name) == 6 &&
                   !memcmp(name, "calloc", 6))
            multiply = true;
        else if (cc::identifier_length(s->name) == 7 &&
                 !memcmp(name, "realloc", 7))
            ai = 1;
        else
            return false;
        const cc::Ctype *ft = cc::type_at(c, s->ty);
        uint32_t nargs = 0;
        if (multiply || ai) {
            nargs = 2;
        } else {
            nargs = 1;
        }
        if (ft->kind != cc::AstTypeFunction ||
            (ft->flags &
             (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) ||
            ft->n != nargs || x->c != nargs ||
            !cc::type_is_pointer(c, ft->base) ||
            !cc::type_is_void(c, cc::type_at(c, ft->base)->base))
            return false;
        for (uint32_t i = 0; i < nargs; i++) {
            cc::AstQualifiedType p = c->types.params[ft->aux + i];
            if (ai && i == 0 ? (!cc::type_is_pointer(c, p) ||
                                !cc::type_is_void(c, cc::type_at(c, p)->base))
                             : cc::ast_type_unqualified(p) !=
                                   cc::ast_type_unqualified(c->t_size))
                return false;
        }
        if (!cc::constant_eval(c, c->lists[x->b + ai], &index) ||
            index.kind != cc::CcValueInteger || index.i < 0)
            return false;
        U128 size = static_cast<U128>(index.i);
        if (multiply) {
            if (!cc::constant_eval(c, c->lists[x->b + 1], &index) ||
                index.kind != cc::CcValueInteger || index.i < 0)
                return false;
            size *= static_cast<U128>(index.i);
        }
        if (size > (cc::type_size(c, c->t_size) == 4 ? UINT32_MAX : UINT64_MAX))
            return false;
        *b = VCC_LITERAL(cc::ObjectBound, .whole = (I128)size,
                         .sub = (I128)size);
        return true;
    }
    if (x->op == cc::AstNodeAddress ||
        (x->op == cc::AstNodeCast && x->aux == cc::AstCastArrayDecay))
        return cc::builtin_object_size_lvalue_bound(c, x->a, b, depth + 1,
                                                    mode);
    if (x->op == cc::AstNodeCast &&
        cc::type_is_pointer(c, cc::node_at(c, x->a)->ty)) {
        if (!cc::builtin_object_size_pointer_bound(c, x->a, b, depth + 1, mode))
            return false;
        if (cc::type_is_pointer(c, x->ty) &&
            cc::type_is_record(c, cc::type_at(c, x->ty)->base)) {
            cc::AstQualifiedType base = cc::type_at(c, x->ty)->base;
            if (!b->storage ||
                (cc::ast_type_unqualified(b->storage) !=
                     cc::ast_type_unqualified(base) &&
                 !(cc::type_is_array(c, b->storage) &&
                   cc::ast_type_unqualified(cc::type_at(c, b->storage)->base) ==
                       cc::ast_type_unqualified(base)))) {
                b->sub = b->whole;
                b->storage = 0;
            }
        }
        return true;
    }
    if (cc::type_is_array(c, x->ty))
        return cc::builtin_object_size_lvalue_bound(c, n, b, depth + 1, mode);
    if (x->op == cc::AstNodeBinary &&
        (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus)) {
        uint32_t p = x->a, i = x->b;
        if (!cc::type_is_pointer(c, cc::node_at(c, p)->ty) &&
            x->aux == lex::LexTokenPlus)
            p = x->b, i = x->a;
        if (!cc::type_is_pointer(c, cc::node_at(c, p)->ty) ||
            !cc::builtin_object_size_pointer_bound(c, p, b, depth + 1, mode) ||
            !cc::constant_eval(c, i, &index) ||
            index.kind != cc::CcValueInteger)
            return false;
        b->offset += (x->aux == lex::LexTokenMinus ? -index.i : index.i) *
                     cc::pointer_element_size(c, cc::node_at(c, p)->ty);
        return true;
    }
    return false;
}

bool builtin_object_size(cc::Unit *unit, uint32_t pointer, unsigned mode,
                         I128 *size)
{
    cc::Context *c = cc::context_of(unit);
    cc::ObjectBound b{};
    if (mode > 3 ||
        !cc::builtin_object_size_pointer_bound(c, pointer, &b, 0, mode))
        return false;
    I128 end = 0;
    if ((mode & 1) && (b.whole < 0 || b.sub < b.whole)) {
        end = b.sub;
    } else {
        end = b.whole;
    }
    if (end < 0)
        return false;
    if (b.offset < 0 || b.offset > end) {
        *size = 0;
    } else {
        *size = end - b.offset;
    }
    return true;
}

} // namespace cc

} // extern "C++"
