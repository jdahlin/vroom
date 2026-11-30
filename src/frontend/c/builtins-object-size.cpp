/* vcc front end: the __builtin_object_size analysis; see builtin-table.c for where a builtin's other facts live */
#include "common/literal.h"
#include "cc-internal.h"

namespace cc
{

/* Object-size queries never evaluate their pointer operand. Track an address's
   enclosing allocation and nearest subobject independently, so modes 0/2 and
   1/3 retain their distinct bounds through casts and pointer arithmetic. */
static uint64_t builtin_object_size_initializer_extent(
    cc::Context *c, cc::ast_qualified_type ty, uint32_t init, unsigned depth)
{
    uint64_t size = cc::type_size(c, ty);
    if (!init || depth > 64)
        return size;
    const cc::node *x = AST_NODE(init);
    if (cc::type_is_array(c, ty) && x->op == cc::AST_NODE_STRING) {
        const cstr *s = &c->strs[x->a];
        uint64_t n = static_cast<uint64_t>(s->n) * s->esz;
        if ((AST_TYPE(c, ty)->flags & cc::AST_TYPE_FLAG_INCOMPLETE) &&
            n > size) {
            return n;
        } else {
            return size;
        }
    }
    if (x->op != cc::AST_NODE_INITIALIZER)
        return size;
    const uint32_t *v = &c->lists[x->b];
    if (x->aux == 1) {
        if (!(AST_TYPE(c, ty)->flags & cc::AST_TYPE_FLAG_INCOMPLETE))
            return size;
        uint64_t es = cc::type_size(c, AST_TYPE(c, ty)->base);
        for (uint32_t i = 0; i < x->c; i++) {
            uint64_t end = (static_cast<uint64_t>(v[3 * i + 1]) + 1) * es;
            if (end > size)
                size = end;
        }
    } else if (cc::type_is_record(c, ty)) {
        const cc::tag *r = &c->tags[AST_TYPE(c, ty)->aux];
        for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
            const cc::field *f = &r->f[i];
            if (!v[i] || f->bitfield || (x->aux == 2 && i != x->a))
                continue;
            uint64_t end =
                f->off / 8 + cc::builtin_object_size_initializer_extent(
                                 c, f->ty, v[i], depth + 1);
            if (end > size)
                size = end;
        }
    }
    return size;
}

/* Only the last array member can use the historical struct-hack bound. */
static bool builtin_object_size_is_flexible_member(cc::Context *c,
                                                   const cc::node *x)
{
    cc::ast_qualified_type t = cc::node_member_field(c, x)->ty;
    if (!cc::type_is_array(c, t) || x->c + 1 != c->tags[x->b].nfield)
        return false;
    if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_INCOMPLETE)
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
    const cc::node *x = AST_NODE(n);
    cc::Value index;
    switch (x->op) {
    case cc::AST_NODE_VARIABLE:
    case cc::AST_NODE_COMPOUND_LITERAL: {
        uint32_t selected;
        if (x->op == cc::AST_NODE_VARIABLE) {
            selected = x->a;
        } else {
            selected = x->b;
        }
        const cc::sym *s = &c->syms[selected];
        if (s->kind != cc::AST_SYMBOL_VARIABLE ||
            (cc::type_is_array(c, s->ty) &&
             ((AST_TYPE(c, s->ty)->flags & cc::AST_TYPE_FLAG_VLA) ||
              ((AST_TYPE(c, s->ty)->flags & cc::AST_TYPE_FLAG_INCOMPLETE) &&
               !s->body))))
            return false;
        *b = VCC_LITERAL(cc::ObjectBound,
                         .whole = cc::builtin_object_size_initializer_extent(
                             c, s->ty, s->body, 0),
                         .storage = s->ty);
        b->sub = b->whole;
        return true;
    }
    case cc::AST_NODE_STRING:
        *b = VCC_LITERAL(cc::ObjectBound, .whole = (uint64_t)c->strs[x->a].n *
                                                   c->strs[x->a].esz);
        b->sub = b->whole;
        return true;
    case cc::AST_NODE_MEMBER: {
        const cc::field *f = cc::node_member_field(c, x);
        if (f->bitfield)
            return false;
        bool flexible = cc::builtin_object_size_is_flexible_member(c, x);
        if (!cc::builtin_object_size_lvalue_bound(c, x->a, b, depth + 1,
                                                  mode)) {
            /* The array's declared subobject bound is independent of the
			   unknown enclosing allocation. Do not invent a whole bound. */
            if (!cc::type_is_array(c, f->ty) ||
                (AST_TYPE(c, f->ty)->flags & cc::AST_TYPE_FLAG_INCOMPLETE) ||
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
             !(AST_TYPE(c, f->ty)->flags & cc::AST_TYPE_FLAG_INCOMPLETE)))
            b->sub = b->offset + cc::type_size(c, f->ty);
        b->storage = f->ty;
        return true;
    }
    case cc::AST_NODE_INDEX:
        if (!cc::builtin_object_size_pointer_bound(c, x->a, b, depth + 1,
                                                   mode) ||
            !cc::constant_eval(c, x->b, &index) ||
            index.kind != cc::CC_VALUE_INTEGER)
            return false;
        b->offset += index.i * cc::pointer_element_size(c, AST_NODE(x->a)->ty);
        if (cc::type_is_record(c, x->ty) && b->storage &&
            (AST_QUALIFIED_TYPE_UNQUALIFIED(b->storage) ==
                 AST_QUALIFIED_TYPE_UNQUALIFIED(x->ty) ||
             (cc::type_is_array(c, b->storage) &&
              AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, b->storage)->base) ==
                  AST_QUALIFIED_TYPE_UNQUALIFIED(x->ty))))
            b->sub = b->offset + cc::type_size(c, x->ty);
        if (b->storage && cc::type_is_array(c, b->storage))
            b->storage = AST_TYPE(c, b->storage)->base;
        return true;
    case cc::AST_NODE_DEREFERENCE:
        return cc::builtin_object_size_pointer_bound(c, x->a, b, depth + 1,
                                                     mode);
    default:
        return false;
    }
}

CC_PRIVATE bool builtin_object_size_pointer_bound(cc::Context *c, uint32_t n,
                                                  cc::ObjectBound *b,
                                                  unsigned depth, unsigned mode)
{
    if (!n || depth > 64)
        return false;
    const cc::node *x = AST_NODE(n);
    cc::Value index;
    if (x->op == cc::AST_NODE_VARIABLE &&
        (c->syms[x->a].flags & cc::AST_SYMBOL_FLAG_OBJECT_SIZE_INITIALIZER))
        return cc::builtin_object_size_pointer_bound(c, c->syms[x->a].body, b,
                                                     depth + 1, mode);
    if (x->op == cc::AST_NODE_CALL && !c->o->no_builtin) {
        uint32_t callee = x->a;
        while (AST_NODE(callee)->op == cc::AST_NODE_CAST ||
               AST_NODE(callee)->op == cc::AST_NODE_ADDRESS)
            callee = AST_NODE(callee)->a;
        if (AST_NODE(callee)->op != cc::AST_NODE_VARIABLE)
            return false;
        const cc::sym *s = &c->syms[AST_NODE(callee)->a];
        if (s->kind != cc::AST_SYMBOL_FUNCTION ||
            !(s->flags & cc::AST_SYMBOL_FLAG_GLOBAL) ||
            s->sc == cc::AST_STORAGE_STATIC || s->asmname ||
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
        const cc::ctype *ft = AST_TYPE(c, s->ty);
        uint32_t nargs;
        if (multiply || ai) {
            nargs = 2;
        } else {
            nargs = 1;
        }
        if (ft->kind != cc::AST_TYPE_FUNCTION ||
            (ft->flags &
             (cc::AST_TYPE_FLAG_NO_PROTOTYPE | cc::AST_TYPE_FLAG_VARIADIC)) ||
            ft->n != nargs || x->c != nargs ||
            !cc::type_is_pointer(c, ft->base) ||
            !cc::type_is_void(c, AST_TYPE(c, ft->base)->base))
            return false;
        for (uint32_t i = 0; i < nargs; i++) {
            cc::ast_qualified_type p = c->params[ft->aux + i];
            if (ai && i == 0 ? (!cc::type_is_pointer(c, p) ||
                                !cc::type_is_void(c, AST_TYPE(c, p)->base))
                             : AST_QUALIFIED_TYPE_UNQUALIFIED(p) !=
                                   AST_QUALIFIED_TYPE_UNQUALIFIED(c->t_size))
                return false;
        }
        if (!cc::constant_eval(c, c->lists[x->b + ai], &index) ||
            index.kind != cc::CC_VALUE_INTEGER || index.i < 0)
            return false;
        u128 size = static_cast<u128>(index.i);
        if (multiply) {
            if (!cc::constant_eval(c, c->lists[x->b + 1], &index) ||
                index.kind != cc::CC_VALUE_INTEGER || index.i < 0)
                return false;
            size *= static_cast<u128>(index.i);
        }
        if (size > (cc::type_size(c, c->t_size) == 4 ? UINT32_MAX : UINT64_MAX))
            return false;
        *b = VCC_LITERAL(cc::ObjectBound, .whole = (i128)size,
                         .sub = (i128)size);
        return true;
    }
    if (x->op == cc::AST_NODE_ADDRESS ||
        (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_ARRAY_DECAY))
        return cc::builtin_object_size_lvalue_bound(c, x->a, b, depth + 1,
                                                    mode);
    if (x->op == cc::AST_NODE_CAST &&
        cc::type_is_pointer(c, AST_NODE(x->a)->ty)) {
        if (!cc::builtin_object_size_pointer_bound(c, x->a, b, depth + 1, mode))
            return false;
        if (cc::type_is_pointer(c, x->ty) &&
            cc::type_is_record(c, AST_TYPE(c, x->ty)->base)) {
            cc::ast_qualified_type base = AST_TYPE(c, x->ty)->base;
            if (!b->storage || (AST_QUALIFIED_TYPE_UNQUALIFIED(b->storage) !=
                                    AST_QUALIFIED_TYPE_UNQUALIFIED(base) &&
                                !(cc::type_is_array(c, b->storage) &&
                                  AST_QUALIFIED_TYPE_UNQUALIFIED(
                                      AST_TYPE(c, b->storage)->base) ==
                                      AST_QUALIFIED_TYPE_UNQUALIFIED(base)))) {
                b->sub = b->whole;
                b->storage = 0;
            }
        }
        return true;
    }
    if (cc::type_is_array(c, x->ty))
        return cc::builtin_object_size_lvalue_bound(c, n, b, depth + 1, mode);
    if (x->op == cc::AST_NODE_BINARY &&
        (x->aux == lex::LEX_TOKEN_PLUS || x->aux == lex::LEX_TOKEN_MINUS)) {
        uint32_t p = x->a, i = x->b;
        if (!cc::type_is_pointer(c, AST_NODE(p)->ty) &&
            x->aux == lex::LEX_TOKEN_PLUS)
            p = x->b, i = x->a;
        if (!cc::type_is_pointer(c, AST_NODE(p)->ty) ||
            !cc::builtin_object_size_pointer_bound(c, p, b, depth + 1, mode) ||
            !cc::constant_eval(c, i, &index) ||
            index.kind != cc::CC_VALUE_INTEGER)
            return false;
        b->offset += (x->aux == lex::LEX_TOKEN_MINUS ? -index.i : index.i) *
                     cc::pointer_element_size(c, AST_NODE(p)->ty);
        return true;
    }
    return false;
}

bool builtin_object_size(cc::Context *c, uint32_t pointer, unsigned mode,
                         i128 *size)
{
    cc::ObjectBound b;
    if (mode > 3 ||
        !cc::builtin_object_size_pointer_bound(c, pointer, &b, 0, mode))
        return false;
    i128 end;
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
