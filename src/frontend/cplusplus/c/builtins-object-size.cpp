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
static uint64_t builtin_object_size_initializer_extent(Context *c,
                                                       AstQualifiedType ty,
                                                       uint32_t init,
                                                       unsigned depth)
{
    uint64_t size = type_size(c, ty);
    if (!init || depth > 64)
        return size;
    const Node *x = node_at(c, init);
    if (type_is_array(c, ty) && x->op == AstNodeString) {
        const Cstr *s = &c->strs[x->a];
        uint64_t n = static_cast<uint64_t>(s->n) * s->esz;
        if ((type_at(c, ty)->flags & AstTypeFlagIncomplete) && n > size) {
            return n;
        }
        return size;
    }
    if (x->op != AstNodeInitializer)
        return size;
    const uint32_t *v = &c->lists[x->b];
    if (x->aux == 1) {
        if (!(type_at(c, ty)->flags & AstTypeFlagIncomplete))
            return size;
        uint64_t es = type_size(c, type_at(c, ty)->base);
        for (uint32_t i = 0; i < x->c; i++) {
            uint64_t end = (static_cast<uint64_t>(v[3 * i + 1]) + 1) * es;
            common::keep_max(size, end);
        }
    } else if (type_is_record(c, ty)) {
        const Tag *r = &c->types.tags[type_at(c, ty)->aux];
        for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
            const Field *f = &r->f[i];
            if (!v[i] || f->bitfield || (x->aux == 2 && i != x->a))
                continue;
            uint64_t end = f->off / 8 + builtin_object_size_initializer_extent(
                                            c, f->ty, v[i], depth + 1);
            common::keep_max(size, end);
        }
    }
    return size;
}

/* Only the last array member can use the historical struct-hack bound. */
static bool builtin_object_size_is_flexible_member(Context *c, const Node *x)
{
    AstQualifiedType t = node_member_field(c, x)->ty;
    if (!type_is_array(c, t) || x->c + 1 != c->types.tags[x->b].nfield)
        return false;
    if (type_at(c, t)->flags & AstTypeFlagIncomplete)
        return true;
    uint64_t n = type_array_length(c, t);
    return c->o->strict_flex_arrays == 0 ||
           (c->o->strict_flex_arrays == 1 && n <= 1) ||
           (c->o->strict_flex_arrays == 2 && n == 0);
}

static bool builtin_object_size_lvalue_bound(Context *c, uint32_t n,
                                             ObjectBound *b, unsigned depth,
                                             unsigned mode)
{
    if (!n || depth > 64)
        return false;
    const Node *x = node_at(c, n);
    Value index{};
    switch (x->op) {
    case AstNodeVariable:
    case AstNodeCompoundLiteral: {
        uint32_t selected = 0;
        if (x->op == AstNodeVariable) {
            selected = x->a;
        } else {
            selected = x->b;
        }
        const Sym *s = &c->syms[selected];
        if (s->kind != AstSymbolVariable ||
            (type_is_array(c, s->ty) &&
             ((type_at(c, s->ty)->flags & AstTypeFlagVla) ||
              ((type_at(c, s->ty)->flags & AstTypeFlagIncomplete) &&
               !s->body))))
            return false;
        *b = VCC_LITERAL(ObjectBound,
                         .whole = builtin_object_size_initializer_extent(
                             c, s->ty, s->body, 0),
                         .storage = s->ty);
        b->sub = b->whole;
        return true;
    }
    case AstNodeString:
        *b = VCC_LITERAL(ObjectBound, .whole = (uint64_t)c->strs[x->a].n *
                                               c->strs[x->a].esz);
        b->sub = b->whole;
        return true;
    case AstNodeMember: {
        const Field *f = node_member_field(c, x);
        if (f->bitfield)
            return false;
        bool flexible = builtin_object_size_is_flexible_member(c, x);
        if (!builtin_object_size_lvalue_bound(c, x->a, b, depth + 1, mode)) {
            /* The array's declared subobject bound is independent of the
			   unknown enclosing allocation. Do not invent a whole bound. */
            if (!type_is_array(c, f->ty) ||
                (type_at(c, f->ty)->flags & AstTypeFlagIncomplete) ||
                (flexible && mode != 3))
                return false;
            *b = VCC_LITERAL(ObjectBound, .whole = -1,
                             .sub = type_size(c, f->ty), .storage = f->ty);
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
            (b->storage && !(type_at(c, f->ty)->flags & AstTypeFlagIncomplete)))
            b->sub = b->offset + type_size(c, f->ty);
        b->storage = f->ty;
        return true;
    }
    case AstNodeIndex:
        if (!builtin_object_size_pointer_bound(c, x->a, b, depth + 1, mode) ||
            !constant_eval(c, x->b, &index) || index.kind != CcValueInteger)
            return false;
        b->offset += index.i * pointer_element_size(c, node_at(c, x->a)->ty);
        if (type_is_record(c, x->ty) && b->storage &&
            (ast_type_unqualified(b->storage) == ast_type_unqualified(x->ty) ||
             (type_is_array(c, b->storage) &&
              ast_type_unqualified(type_at(c, b->storage)->base) ==
                  ast_type_unqualified(x->ty))))
            b->sub = b->offset + type_size(c, x->ty);
        if (b->storage && type_is_array(c, b->storage))
            b->storage = type_at(c, b->storage)->base;
        return true;
    case AstNodeDereference:
        return builtin_object_size_pointer_bound(c, x->a, b, depth + 1, mode);
    default:
        return false;
    }
}

bool builtin_object_size_pointer_bound(Context *c, uint32_t n, ObjectBound *b,
                                       unsigned depth, unsigned mode)
{
    if (!n || depth > 64)
        return false;
    const Node *x = node_at(c, n);
    Value index{};
    if (x->op == AstNodeVariable &&
        (c->syms[x->a].flags & AstSymbolFlagObjectSizeInitializer))
        return builtin_object_size_pointer_bound(c, c->syms[x->a].body, b,
                                                 depth + 1, mode);
    if (x->op == AstNodeCall && !c->o->no_builtin) {
        uint32_t callee = x->a;
        while (node_at(c, callee)->op == AstNodeCast ||
               node_at(c, callee)->op == AstNodeAddress)
            callee = node_at(c, callee)->a;
        if (node_at(c, callee)->op != AstNodeVariable)
            return false;
        const Sym *s = &c->syms[node_at(c, callee)->a];
        if (s->kind != AstSymbolFunction || !(s->flags & AstSymbolFlagGlobal) ||
            s->sc == AstStorageStatic || s->asmname ||
            library_builtin_is_disabled(
                c->o, identifier_string(s->name),
                static_cast<size_t>(identifier_length(s->name))))
            return false;
        const char *name = identifier_string(s->name);
        uint32_t ai = 0;
        bool multiply = false;
        if (identifier_length(s->name) == 6 && !memcmp(name, "malloc", 6)) {
        } else if (identifier_length(s->name) == 6 &&
                   !memcmp(name, "calloc", 6))
            multiply = true;
        else if (identifier_length(s->name) == 7 && !memcmp(name, "realloc", 7))
            ai = 1;
        else
            return false;
        const Ctype *ft = type_at(c, s->ty);
        uint32_t nargs = 0;
        if (multiply || ai) {
            nargs = 2;
        } else {
            nargs = 1;
        }
        if (ft->kind != AstTypeFunction ||
            (ft->flags & (AstTypeFlagNoPrototype | AstTypeFlagVariadic)) ||
            ft->n != nargs || x->c != nargs || !type_is_pointer(c, ft->base) ||
            !type_is_void(c, type_at(c, ft->base)->base))
            return false;
        for (uint32_t i = 0; i < nargs; i++) {
            AstQualifiedType p = c->types.params[ft->aux + i];
            if (ai && i == 0 ? (!type_is_pointer(c, p) ||
                                !type_is_void(c, type_at(c, p)->base))
                             : ast_type_unqualified(p) !=
                                   ast_type_unqualified(c->t_size))
                return false;
        }
        if (!constant_eval(c, c->lists[x->b + ai], &index) ||
            index.kind != CcValueInteger || index.i < 0)
            return false;
        U128 size = static_cast<U128>(index.i);
        if (multiply) {
            if (!constant_eval(c, c->lists[x->b + 1], &index) ||
                index.kind != CcValueInteger || index.i < 0)
                return false;
            size *= static_cast<U128>(index.i);
        }
        if (size > (type_size(c, c->t_size) == 4 ? UINT32_MAX : UINT64_MAX))
            return false;
        *b = VCC_LITERAL(ObjectBound, .whole = (I128)size, .sub = (I128)size);
        return true;
    }
    if (x->op == AstNodeAddress ||
        (x->op == AstNodeCast && x->aux == AstCastArrayDecay))
        return builtin_object_size_lvalue_bound(c, x->a, b, depth + 1, mode);
    if (x->op == AstNodeCast && type_is_pointer(c, node_at(c, x->a)->ty)) {
        if (!builtin_object_size_pointer_bound(c, x->a, b, depth + 1, mode))
            return false;
        if (type_is_pointer(c, x->ty) &&
            type_is_record(c, type_at(c, x->ty)->base)) {
            AstQualifiedType base = type_at(c, x->ty)->base;
            if (!b->storage ||
                (ast_type_unqualified(b->storage) !=
                     ast_type_unqualified(base) &&
                 !(type_is_array(c, b->storage) &&
                   ast_type_unqualified(type_at(c, b->storage)->base) ==
                       ast_type_unqualified(base)))) {
                b->sub = b->whole;
                b->storage = 0;
            }
        }
        return true;
    }
    if (type_is_array(c, x->ty))
        return builtin_object_size_lvalue_bound(c, n, b, depth + 1, mode);
    if (x->op == AstNodeBinary &&
        (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus)) {
        uint32_t p = x->a, i = x->b;
        if (!type_is_pointer(c, node_at(c, p)->ty) &&
            x->aux == lex::LexTokenPlus)
            p = x->b, i = x->a;
        if (!type_is_pointer(c, node_at(c, p)->ty) ||
            !builtin_object_size_pointer_bound(c, p, b, depth + 1, mode) ||
            !constant_eval(c, i, &index) || index.kind != CcValueInteger)
            return false;
        b->offset += (x->aux == lex::LexTokenMinus ? -index.i : index.i) *
                     pointer_element_size(c, node_at(c, p)->ty);
        return true;
    }
    return false;
}

bool builtin_object_size(Unit *unit, uint32_t pointer, unsigned mode,
                         I128 *size)
{
    Context *c = context_of(unit);
    ObjectBound b{};
    if (mode > 3 || !builtin_object_size_pointer_bound(c, pointer, &b, 0, mode))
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
