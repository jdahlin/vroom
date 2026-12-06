/* vcc front end: types: interning, predicates, compatibility (C11 6.2.7) */
#include "frontend/vector-layout.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
const cc::BasicTypeLayout basic_types[cc::AST_TYPE_POINTER] = {
    [cc::AST_TYPE_VOID] = {.size = 1, .align = 1},
    [cc::AST_TYPE_BOOL] = {.size = 1, .align = 1},
    [cc::AST_TYPE_CHAR] = {.size = 1, .align = 1},
    [cc::AST_TYPE_SIGNED_CHAR] = {.size = 1, .align = 1},
    [cc::AST_TYPE_UNSIGNED_CHAR] = {.size = 1, .align = 1},
    [cc::AST_TYPE_SHORT] = {.size = 2, .align = 2},
    [cc::AST_TYPE_UNSIGNED_SHORT] = {.size = 2, .align = 2},
    [cc::AST_TYPE_INT] = {.size = 4, .align = 4},
    [cc::AST_TYPE_UNSIGNED_INT] = {.size = 4, .align = 4},
    [cc::AST_TYPE_LONG] = {.size = 8, .align = 8},
    [cc::AST_TYPE_UNSIGNED_LONG] = {.size = 8, .align = 8},
    [cc::AST_TYPE_LONG_LONG] = {.size = 8, .align = 8},
    [cc::AST_TYPE_UNSIGNED_LONG_LONG] = {.size = 8, .align = 8},
    [cc::AST_TYPE_INT128] = {.size = 16, .align = 16},
    [cc::AST_TYPE_UINT128] = {.size = 16, .align = 16},
    [cc::AST_TYPE_BFLOAT16] = {.size = 2, .align = 2},
    [cc::AST_TYPE_FLOAT16] = {.size = 2, .align = 2},
    [cc::AST_TYPE_FLOAT] = {.size = 4, .align = 4},
    [cc::AST_TYPE_DOUBLE] = {.size = 8, .align = 8},
    [cc::AST_TYPE_LONG_DOUBLE] = {.size = 16, .align = 16},
    [cc::AST_TYPE_FLOAT128] = {.size = 16, .align = 16},
};
CC_PRIVATE bool type_is_bitint(cc::Context *c, cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);
    return k == cc::AST_TYPE_BITINT || k == cc::AST_TYPE_UNSIGNED_BITINT;
}
CC_PRIVATE bool type_is_integer(cc::Context *c, cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);
    return cc::type_kind_is_integer(k) || k == cc::AST_TYPE_ENUM;
}
CC_PRIVATE bool type_is_float(cc::Context *c, cc::ast_qualified_type t)
{
    return cc::type_kind_is_float(AST_TYPE_KIND(c, t));
}
CC_PRIVATE bool type_is_arithmetic(cc::Context *c, cc::ast_qualified_type t)
{
    return cc::type_is_integer(c, t) || cc::type_is_float(c, t);
}
CC_PRIVATE bool type_is_pointer(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE_KIND(c, t) == cc::AST_TYPE_POINTER;
}
CC_PRIVATE bool type_is_scalar(cc::Context *c, cc::ast_qualified_type t)
{
    return cc::type_is_arithmetic(c, t) || cc::type_is_pointer(c, t);
}
CC_PRIVATE bool type_is_void(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE_KIND(c, t) == cc::AST_TYPE_VOID;
}
CC_PRIVATE bool type_is_array(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE_KIND(c, t) == cc::AST_TYPE_ARRAY;
}
CC_PRIVATE bool type_is_function(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE_KIND(c, t) == cc::AST_TYPE_FUNCTION;
}
CC_PRIVATE bool type_is_record(cc::Context *c, cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);
    return k == cc::AST_TYPE_STRUCT || k == cc::AST_TYPE_UNION;
}
CC_PRIVATE bool type_is_vector(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE_KIND(c, t) == cc::AST_TYPE_VECTOR;
}
CC_PRIVATE bool type_is_bool_vector(cc::Context *c, cc::ast_qualified_type t)
{
    return cc::type_is_vector(c, t) &&
           AST_TYPE_KIND(c, AST_TYPE(c, t)->base) == cc::AST_TYPE_BOOL;
}
/* initialized by a list of elements */
CC_PRIVATE bool type_is_complex(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE_KIND(c, t) == cc::AST_TYPE_STRUCT &&
           (c->tags[AST_TYPE(c, t)->aux].flags & cc::AST_RECORD_FLAG_COMPLEX);
}
CC_PRIVATE bool type_is_initializer_aggregate(cc::Context *c,
                                              cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);
    return (k == cc::AST_TYPE_STRUCT && !cc::type_is_complex(c, t)) ||
           k == cc::AST_TYPE_UNION || k == cc::AST_TYPE_ARRAY ||
           k == cc::AST_TYPE_VECTOR;
}

CC_PRIVATE cc::ast_qualified_type canon(cc::Context *c,
                                        cc::ast_qualified_type t)
{
    return AST_QUALIFIED_TYPE(AST_TYPE(c, t)->canon,
                              AST_QUALIFIED_TYPE_QUALIFIERS(t));
}

CC_PRIVATE bool type_is_signed(cc::Context *c, cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);

    if (k == cc::AST_TYPE_ENUM)
        return cc::type_is_signed(c, AST_TYPE(c, t)->base);
    if (k == cc::AST_TYPE_CHAR)
        return !c->o->unsigned_char;
    return k == cc::AST_TYPE_SIGNED_CHAR || k == cc::AST_TYPE_SHORT ||
           k == cc::AST_TYPE_INT || k == cc::AST_TYPE_LONG ||
           k == cc::AST_TYPE_LONG_LONG || k == cc::AST_TYPE_INT128 ||
           k == cc::AST_TYPE_BITINT;
}

CC_PRIVATE uint32_t type_hash(const cc::ctype *t)
{
    uint64_t h = static_cast<uint64_t>(t->kind) * 0x9E3779B97F4A7C15ull;

    h ^= t->base + 0x632BE59BD9B4E019ull + (h << 6) + (h >> 2);
    h ^= t->n + 0x8CB92BA72F3D8DD7ull + (h << 6) + (h >> 2);
    h ^= t->aux + static_cast<uint64_t>(t->flags) * 31 + t->align * 131 +
         static_cast<uint64_t>(t->ext) * 7919 + (h << 6) + (h >> 2);
    return static_cast<uint32_t>(h ^ (h >> 32));
}

static bool type_equal(const cc::ctype *a, const cc::ctype *b)
{
    return a->kind == b->kind && a->flags == b->flags && a->base == b->base &&
           a->n == b->n && a->aux == b->aux && a->align == b->align &&
           a->size == b->size && a->ext == b->ext;
}

/* intern a type (records and enums are created with cc_type_new) */
CC_PRIVATE uint32_t type_intern(cc::Context *c, const cc::ctype *t)
{
    uint32_t h = cc::type_hash(t), m = c->tyhcap - 1;

    for (uint32_t i = h & m;; i = (i + 1) & m) {
        uint32_t e = c->tyhash[i];

        if (!e) {
            uint32_t idx;

            if (c->dr_on) [[unlikely]]
                return cc::replay_type_intern(
                    c, t); /* (a region's own table: first use of t in it) */
            idx = c->nty++;

            c->ty[idx] = *t;
            if (!(t->flags & cc::AST_TYPE_FLAG_ALIGNED))
                c->ty[idx].canon = idx;
            c->tyhash[i] = idx;
            if (c->nty * 2 > c->tyhcap) { /* grow */
                uint32_t ncap = c->tyhcap * 2,
                         *nh = static_cast<uint32_t *>(
                             cc::heap_allocate(c, ncap * sizeof(uint32_t)));

                memset(nh, 0, ncap * sizeof(uint32_t));
                for (auto entry : common::vspan(c->tyhash, c->tyhcap)) {
                    uint32_t x = entry, k;

                    if (!x)
                        continue;
                    for (k = cc::type_hash(&c->ty[x]) & (ncap - 1); nh[k];
                         k = (k + 1) & (ncap - 1))
                        ;
                    nh[k] = x;
                }
                c->tyhash = nh;
                c->tyhcap = ncap;
            }
            return idx;
        }
        if (cc::type_equal(&c->ty[e], t)) {
            return e;
        }
    }
}

CC_PRIVATE uint32_t type_new(cc::Context *c, int kind)
{
    uint32_t idx = c->nty++;

    memset(&c->ty[idx], 0, sizeof(cc::ctype));
    c->ty[idx].kind = static_cast<uint8_t>(kind);
    c->ty[idx].canon = idx;
    if (c->dr_on) [[unlikely]]
        cc::replay_type_new_log(
            c, idx); /* (frontend/c/replay.cpp: the type log) */
    return idx;
}

/* Bit-precise integers retain a storage kind for scalar lowering, but their
   precision makes them distinct from all standard integer types. */
CC_PRIVATE cc::ast_qualified_type type_bitint(cc::Context *c, unsigned bits,
                                              bool unsign)
{
    if (bits > 128) {
        uint8_t selected;
        if (unsign) {
            selected = cc::AST_TYPE_UNSIGNED_BITINT;
        } else {
            selected = cc::AST_TYPE_BITINT;
        }
        cc::ctype t = {.kind = static_cast<uint8_t>(selected),
                       .align = 8,
                       .size = 8 * ((static_cast<uint64_t>(bits) + 63) / 64),
                       .n = bits};
        return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
    }
    unsigned size;
    if (bits <= 8) {
        size = 1;
    } else if (bits <= 16) {
        size = 2;
    } else if (bits <= 32) {
        size = 4;
    } else if (bits <= 64) {
        size = 8;
    } else {
        size = 16;
    }
    int kind;
    if (size == 1) {
        kind = cc::AST_TYPE_SIGNED_CHAR;
    } else if (size == 2) {
        kind = cc::AST_TYPE_SHORT;
    } else if (size == 4) {
        kind = cc::AST_TYPE_INT;
    } else if (size == 8) {
        kind = cc::AST_TYPE_LONG_LONG;
    } else {
        kind = cc::AST_TYPE_INT128;
    }
    unsigned int selected_2;
    if (size > 8 && (CC_X86_64(c) || PP_IS_WASM(c->o->target))) {
        selected_2 = 8;
    } else {
        selected_2 = size;
    }
    cc::ctype t = {.kind = static_cast<uint8_t>(kind + unsign),
                   .align = selected_2,
                   .size = size,
                   .n = bits};

    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

CC_PRIVATE unsigned type_integer_bits(cc::Context *c, cc::ast_qualified_type t)
{
    if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_ENUM)
        return cc::type_integer_bits(c, AST_TYPE(c, t)->base);
    if (cc::type_kind_is_integer(AST_TYPE_KIND(c, t)) &&
        !(AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
        AST_TYPE(c, t)->n)
        return AST_TYPE(c, t)->n;
    return static_cast<unsigned>(cc::type_size(c, t)) * 8;
}

CC_PRIVATE cc::ast_qualified_type type_pointer(cc::Context *c,
                                               cc::ast_qualified_type base)
{
    uint32_t i = c->ptrc[base];

    /* the cache may be stale (a restored snapshot): the entry must still be the pointer */
    if (i >= c->ptr_lo && i < c->nty)
        [[likely]] { /* (ptr_lo: 1, or a recorded region's first type) */
        const cc::ctype *p = &c->ty[i];

        if (p->kind == cc::AST_TYPE_POINTER && !p->flags && !p->ext &&
            p->base == base &&
            p->align == CC_PTRSIZE(c)) /* (ext: a C++ reference) */
            return AST_QUALIFIED_TYPE(i, 0);
    }
    {
        cc::ctype t = {.kind = cc::AST_TYPE_POINTER,
                       .align = CC_PTRSIZE(c),
                       .size = CC_PTRSIZE(c),
                       .base = base};

        i = cc::type_intern(c, &t);
        c->ptrc[base] = i;
        return AST_QUALIFIED_TYPE(i, 0);
    }
}

CC_PRIVATE cc::ast_qualified_type
type_array(cc::Context *c, cc::ast_qualified_type elem, uint64_t n, int flags)
{
    const cc::ctype *e = AST_TYPE(c, elem);
    cc::ctype t = {.kind = cc::AST_TYPE_ARRAY,
                   .flags = static_cast<uint8_t>(flags),
                   .align = e->align,
                   .base = elem};

    if (!(flags & (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA))) {
        t.n = static_cast<uint32_t>(n);
        t.aux = static_cast<uint32_t>(n >> 32);
        t.size = e->size * n;
    }
    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

CC_PRIVATE uint64_t type_array_length(cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *a = AST_TYPE(c, t);

    return a->n | static_cast<uint64_t>(a->aux) << 32;
}

CC_PRIVATE cc::ast_qualified_type
type_vla(cc::Context *c, cc::ast_qualified_type elem, uint32_t sizenode)
{
    cc::ctype t = {.kind = cc::AST_TYPE_ARRAY,
                   .flags = cc::AST_TYPE_FLAG_VLA,
                   .align = AST_TYPE(c, elem)->align,
                   .base = elem,
                   .n = sizenode};

    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

CC_PRIVATE uint32_t type_function_hash(cc::ast_qualified_type ret,
                                       const cc::ast_qualified_type *par,
                                       uint32_t n, int flags)
{
    uint32_t h =
        (ret * 0x9E3779B1u) ^ (n * 0x85EBCA77u) ^ static_cast<uint32_t>(flags);

    for (auto type : common::vspan(par, n))
        h = (h ^ type) * 0x01000193u;
    return h ^ (h >> 15);
}

/* function types have their own table: the key includes the parameter list */
/* add qualifiers; on an array type they belong to the element type (C11 6.7.3p9) */
CC_PRIVATE cc::ast_qualified_type type_qualify(cc::Context *c,
                                               cc::ast_qualified_type t, int q)
{
    const cc::ctype *x = AST_TYPE(c, t);

    if (!q)
        return t;
    if (x->kind == cc::AST_TYPE_ARRAY) {
        cc::ast_qualified_type e = cc::type_qualify(c, x->base, q);

        if (x->flags & cc::AST_TYPE_FLAG_VLA)
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(cc::type_vla(c, e, x->n)),
                AST_QUALIFIED_TYPE_QUALIFIERS(t));
        return AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(cc::type_array(
                                      c, e,
                                      x->flags & cc::AST_TYPE_FLAG_INCOMPLETE
                                          ? 0
                                          : cc::type_array_length(c, t),
                                      x->flags & cc::AST_TYPE_FLAG_INCOMPLETE)),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(t));
    }
    return AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(t),
                              AST_QUALIFIED_TYPE_QUALIFIERS(t) |
                                  (cc::ast_qualified_type)q);
}

CC_PRIVATE cc::ast_qualified_type
type_function(cc::Context *c, cc::ast_qualified_type ret,
              const cc::ast_qualified_type *par, uint32_t n, int flags)
{
    uint32_t m = c->fnhcap - 1;

    for (uint32_t i = cc::type_function_hash(ret, par, n, flags) & m;;
         i = (i + 1) & m) {
        uint32_t e = c->fnhash[i];

        if (!e) {
            uint32_t idx;

            if (c->dr_on) [[unlikely]]
                return cc::replay_type_function(
                    c, ret, par, n,
                    flags); /* (a region's own table: first use) */
            idx = cc::type_new(c, cc::AST_TYPE_FUNCTION);
            cc::ctype *t = &c->ty[idx];

            t->flags = static_cast<uint8_t>(flags),
            t->ext = static_cast<uint16_t>(flags >> 8), t->base = ret, t->n = n,
            t->size = 1, t->align = 4;
            t->aux = c->nparams;
            if (n) /* par is NULL for an implicit or unprototyped function: memcpy(_, NULL, 0) is UB */
                memcpy(&c->params[c->nparams], par,
                       n * sizeof(cc::ast_qualified_type));
            c->nparams += n;
            c->fnhash[i] = idx;
            if (++c->nfn * 2 > c->fnhcap) {
                uint32_t ncap = c->fnhcap * 2,
                         *nh = static_cast<uint32_t *>(
                             cc::heap_allocate(c, ncap * sizeof(uint32_t)));

                memset(nh, 0, ncap * sizeof(uint32_t));
                for (auto entry : common::vspan(c->fnhash, c->fnhcap)) {
                    uint32_t x = entry, k;
                    const cc::ctype *f = &c->ty[x];

                    if (!x)
                        continue;
                    for (k = cc::type_function_hash(f->base, &c->params[f->aux],
                                                    f->n,
                                                    f->flags | f->ext << 8) &
                             (ncap - 1);
                         nh[k]; k = (k + 1) & (ncap - 1))
                        ;
                    nh[k] = x;
                }
                c->fnhash = nh;
                c->fnhcap = ncap;
            }
            return AST_QUALIFIED_TYPE(idx, 0);
        }
        {
            const cc::ctype *x = &c->ty[e];

            if (x->base == ret && x->n == n &&
                (x->flags | x->ext << 8) == flags) {
                const cc::ast_qualified_type *xp =
                    &c->params[x->aux]; /* (short lists: no memcmp call) */
                uint32_t k = 0;

                while (k < n && xp[k] == par[k])
                    k++;
                if (k == n)
                    return AST_QUALIFIED_TYPE(e, 0);
            }
        }
    }
}

/*
 * t with the function type in it (t itself, or what a pointer points to, through pointers) given
 * x86-64 calling convention conv (CC_FNABI_*, 0: the target's own); 0 if t has no function type
 */
CC_PRIVATE cc::ast_qualified_type ty_fnabi(cc::Context *c,
                                           cc::ast_qualified_type t, int conv)
{
    const cc::ctype *x = AST_TYPE(c, t);

    if (x->kind == cc::AST_TYPE_FUNCTION)
        return AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(cc::type_function(
                                      c, x->base, &c->params[x->aux], x->n,
                                      (x->flags & 0xff) | conv << 8)),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(t));
    if (x->kind == cc::AST_TYPE_POINTER &&
        !(x->flags & cc::AST_TYPE_FLAG_BLOCK)) {
        cc::ast_qualified_type b = cc::ty_fnabi(c, x->base, conv);

        if (b) {
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(cc::type_pointer(c, b)),
                AST_QUALIFIED_TYPE_QUALIFIERS(t));
        } else {
            return 0;
        }
    }
    return 0;
}

/* GNU vector of total size bytes with elements elem */
CC_PRIVATE cc::ast_qualified_type
type_vector(cc::Context *c, cc::ast_qualified_type elem, uint32_t size)
{
    const cc::ctype *e = AST_TYPE(c, elem);
    cc::ctype t = {.kind = cc::AST_TYPE_VECTOR,
                   .align = vector_alignment(size, PP_IS_WASM(c->o->target) ||
                                                       CC_X86_64(c)),
                   .size = size,
                   .base = AST_QUALIFIED_TYPE_UNQUALIFIED(elem)};

    if (e->size) {
        t.n = static_cast<uint32_t>(size / e->size);
    } else {
        t.n = 0;
    }
    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

/* aligned typedef variant: same type, other alignment */
CC_PRIVATE cc::ast_qualified_type
type_aligned(cc::Context *c, cc::ast_qualified_type t, uint32_t align)
{
    cc::ctype v = *AST_TYPE(c, t);

    if (v.align == align && !(v.flags & cc::AST_TYPE_FLAG_ALIGNED))
        return t;
    v.align = align;
    v.flags |= cc::AST_TYPE_FLAG_ALIGNED;
    {
        uint32_t i = cc::type_intern(c, &v);

        c->ty[i].canon = AST_TYPE(c, t)->canon;
        return AST_QUALIFIED_TYPE(i, AST_QUALIFIED_TYPE_QUALIFIERS(t));
    }
}

/*
 * _Atomic(AST_TYPE): a type of its own (not compatible with AST_TYPE), laid out as clang
 * does: a size up to 16 bytes is rounded up to a power of 2, which is also
 * the alignment (_Atomic struct { char a[3]; } is 4/4).  n keeps AST_TYPE.
 */
CC_PRIVATE cc::ast_qualified_type
type_atomic(cc::Context *c, cc::ast_qualified_type t, uint32_t loc)
{
    cc::ctype v = *AST_TYPE(c, t);

    if (v.flags & cc::AST_TYPE_FLAG_ATOMIC)
        return t;
    if (v.kind == cc::AST_TYPE_SVE_BUILTIN) {
        cc::report_error(c, loc,
                         "_Atomic cannot be applied to sizeless type '%s'",
                         cc::tyname(c, t));
        return t;
    }
    if (v.kind == cc::AST_TYPE_ARRAY || v.kind == cc::AST_TYPE_FUNCTION) {
        cc::report_error(c, loc, "_Atomic cannot be applied to %s type '%s' ",
                         v.kind == cc::AST_TYPE_ARRAY ? "array" : "function",
                         cc::tyname(c, t));
        return t;
    }
    if (!cc::type_complete(c, t)) {
        cc::report_error(c, loc,
                         "_Atomic cannot be applied to incomplete type '%s' ",
                         cc::tyname(c, t));
        cc::report_forward_note(c, t);
        return t;
    }
    if (cc::type_kind_is_integer(v.kind) && v.n) {
        cc::report_error(c, loc,
                         "_Atomic cannot be applied to integer type '%s' ",
                         cc::tyname(c, t));
        return t;
    }
    if (v.kind == cc::AST_TYPE_VECTOR) {
        cc::report_error(c, loc,
                         "_Atomic vector types are not supported by vcc");
        return t;
    }
    v.flags = static_cast<uint8_t>((v.flags & ~cc::AST_TYPE_FLAG_ALIGNED) |
                                   cc::AST_TYPE_FLAG_ATOMIC);
    v.n = AST_QUALIFIED_TYPE_INDEX(t);
    if (v.size && v.size <= 16) {
        uint64_t s = 1;

        while (s < v.size)
            s <<= 1;
        v.size = s;
        v.align = static_cast<uint32_t>(s);
    }
    return AST_QUALIFIED_TYPE(cc::type_intern(c, &v),
                              AST_QUALIFIED_TYPE_QUALIFIERS(t));
}

CC_PRIVATE uint64_t type_size(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE(c, t)->size;
}
CC_PRIVATE uint32_t type_alignment(cc::Context *c, cc::ast_qualified_type t)
{
    return AST_TYPE(c, t)->align;
}

CC_PRIVATE bool type_complete(cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *x = AST_TYPE(c, t);

    switch (x->kind) {
    case cc::AST_TYPE_VOID:
        return false;
    case cc::AST_TYPE_ARRAY:
        return !(x->flags & cc::AST_TYPE_FLAG_INCOMPLETE);
    case cc::AST_TYPE_STRUCT:
    case cc::AST_TYPE_UNION:
    case cc::AST_TYPE_ENUM:
        return c->tags[x->aux].flags & cc::AST_RECORD_FLAG_COMPLETE;
    default:
        return true;
    }
}

/* integer conversion rank */
CC_PRIVATE int type_rank(cc::Context *c, cc::ast_qualified_type t)
{
    switch (AST_TYPE_KIND(c, t)) {
    case cc::AST_TYPE_BOOL:
        return 1;
    case cc::AST_TYPE_CHAR:
    case cc::AST_TYPE_SIGNED_CHAR:
    case cc::AST_TYPE_UNSIGNED_CHAR:
        return 2;
    case cc::AST_TYPE_SHORT:
    case cc::AST_TYPE_UNSIGNED_SHORT:
        return 3;
    case cc::AST_TYPE_INT:
    case cc::AST_TYPE_UNSIGNED_INT:
        return 4;
    case cc::AST_TYPE_LONG:
    case cc::AST_TYPE_UNSIGNED_LONG:
        return 5;
    case cc::AST_TYPE_LONG_LONG:
    case cc::AST_TYPE_UNSIGNED_LONG_LONG:
        return 6;
    case cc::AST_TYPE_INT128:
    case cc::AST_TYPE_UINT128:
        return 7;
    case cc::AST_TYPE_BITINT:
    case cc::AST_TYPE_UNSIGNED_BITINT:
        return 8;
    case cc::AST_TYPE_ENUM:
        return cc::type_rank(c, AST_TYPE(c, t)->base);
    default:
        return 0;
    }
}

CC_PRIVATE cc::ast_qualified_type type_basic(int k)
{
    return AST_QUALIFIED_TYPE(k, 0);
}

CC_PRIVATE cc::ast_qualified_type type_unsigned(cc::Context *c,
                                                cc::ast_qualified_type t)
{
    if (cc::type_kind_is_integer(AST_TYPE_KIND(c, t)) && AST_TYPE(c, t)->n &&
        !(AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC))
        return cc::type_bitint(c, AST_TYPE(c, t)->n, true);
    switch (AST_TYPE_KIND(c, t)) {
    case cc::AST_TYPE_CHAR:
    case cc::AST_TYPE_SIGNED_CHAR:
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_CHAR);
    case cc::AST_TYPE_SHORT:
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_SHORT);
    case cc::AST_TYPE_INT:
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_INT);
    case cc::AST_TYPE_LONG:
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG);
    case cc::AST_TYPE_LONG_LONG:
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
    case cc::AST_TYPE_INT128:
        return cc::type_basic(cc::AST_TYPE_UINT128);
    case cc::AST_TYPE_ENUM:
        return cc::type_unsigned(c, AST_TYPE(c, t)->base);
    default:
        return AST_QUALIFIED_TYPE_UNQUALIFIED(t);
    }
}

/* the result of comparing vectors of type v: signed integers of the lane size */
CC_PRIVATE cc::ast_qualified_type type_vector_mask(cc::Context *c,
                                                   cc::ast_qualified_type v)
{
    if (cc::type_is_bool_vector(c, v))
        return AST_QUALIFIED_TYPE_UNQUALIFIED(v);
    auto es = static_cast<uint32_t>(AST_TYPE(c, AST_TYPE(c, v)->base)->size);
    int k = es == 1   ? cc::AST_TYPE_SIGNED_CHAR
            : es == 2 ? cc::AST_TYPE_SHORT
            : es == 4 ? cc::AST_TYPE_INT
            : es == 8 ? CC_I64(c, false)
                      : cc::AST_TYPE_INT128;

    return cc::type_vector(c, cc::type_basic(k),
                           static_cast<uint32_t>(AST_TYPE(c, v)->size));
}

/* integer promotion (bit-fields are handled by the caller) */
CC_PRIVATE cc::ast_qualified_type type_promote(cc::Context *c,
                                               cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);

    if (k == cc::AST_TYPE_ENUM)
        return cc::type_promote(c, AST_TYPE(c, t)->base);
    if (cc::type_kind_is_integer(k) && !AST_TYPE(c, t)->n &&
        cc::type_rank(c, t) < 4)
        return cc::type_basic(cc::AST_TYPE_INT);
    return AST_QUALIFIED_TYPE(AST_TYPE(c, t)->canon, 0);
}

CC_PRIVATE cc::ast_qualified_type
type_arithmetic_conversion(cc::Context *c, cc::ast_qualified_type a,
                           cc::ast_qualified_type b)
{
    int ka, kb;

    if (cc::type_is_float(c, a) || cc::type_is_float(c, b)) {
        if (cc::type_is_float(c, a)) {
            ka = static_cast<int>(AST_TYPE_KIND(c, a));
        } else {
            ka = 0;
        }
        if (cc::type_is_float(c, b)) {
            kb = static_cast<int>(AST_TYPE_KIND(c, b));
        } else {
            kb = 0;
        }
        int selected;
        if (ka > kb) {
            selected = ka;
        } else {
            selected = kb;
        }
        return cc::type_basic(selected);
    }
    a = cc::type_promote(c, a);
    b = cc::type_promote(c, b);
    if (a == b)
        return a;
    {
        bool sa = cc::type_is_signed(c, a), sb = cc::type_is_signed(c, b);
        int ra = cc::type_rank(c, a), rb = cc::type_rank(c, b);

        if (AST_TYPE(c, a)->n || AST_TYPE(c, b)->n) {
            ra = static_cast<int>(cc::type_integer_bits(c, a)) * 16 +
                 (AST_TYPE(c, a)->n ? 0 : ra);
            rb = static_cast<int>(cc::type_integer_bits(c, b)) * 16 +
                 (AST_TYPE(c, b)->n ? 0 : rb);
        }

        if (sa == sb) {
            if (ra >= rb) {
                return a;
            } else {
                return b;
            }
        }
        if (!sa && ra >= rb)
            return a;
        if (!sb && rb >= ra)
            return b;
        /* signed operand has greater rank */
        if (sa && cc::type_integer_bits(c, a) > cc::type_integer_bits(c, b))
            return a;
        if (sb && cc::type_integer_bits(c, b) > cc::type_integer_bits(c, a))
            return b;
        cc::ast_qualified_type selected_2;
        if (sa) {
            selected_2 = a;
        } else {
            selected_2 = b;
        }
        return cc::type_unsigned(c, selected_2);
    }
}

static bool type_is_compatible_qualified(cc::Context *c,
                                         cc::ast_qualified_type a,
                                         cc::ast_qualified_type b)
{
    return AST_QUALIFIED_TYPE_QUALIFIERS(a) ==
               AST_QUALIFIED_TYPE_QUALIFIERS(b) &&
           cc::type_is_compatible(c, a, b);
}

/* GNU transparent unions accept a member type in a function prototype.
   This does not make the union and that member compatible as object types. */
static bool type_is_compatible_parameter(cc::Context *c,
                                         cc::ast_qualified_type a,
                                         cc::ast_qualified_type b)
{
    if (cc::type_is_compatible(c, a, b))
        return true;
    const cc::ctype *x = AST_TYPE(c, cc::canon(c, a)),
                    *y = AST_TYPE(c, cc::canon(c, b));
    if (x->kind == cc::AST_TYPE_UNION && y->kind == cc::AST_TYPE_UNION)
        return false;
    if (y->kind == cc::AST_TYPE_UNION) {
        x = y;
        b = a;
    }
    if (x->kind != cc::AST_TYPE_UNION ||
        !(x->flags & cc::AST_TYPE_FLAG_TRANSPARENT))
        return false;
    const cc::tag *r = &c->tags[x->aux];
    for (const auto &entry : r->fields_range())
        if (cc::type_is_compatible(c, entry.ty, b))
            return true;
    return false;
}

CC_PRIVATE bool type_is_compatible(cc::Context *c, cc::ast_qualified_type a,
                                   cc::ast_qualified_type b)
{
    const cc::ctype *x, *y;

    a = cc::canon(c, a), b = cc::canon(c, b);
    if (AST_QUALIFIED_TYPE_INDEX(a) == AST_QUALIFIED_TYPE_INDEX(b))
        return true;
    x = AST_TYPE(c, a), y = AST_TYPE(c, b);
    if ((x->flags ^ y->flags) & cc::AST_TYPE_FLAG_ATOMIC)
        return false;
    if (x->flags & cc::AST_TYPE_FLAG_ATOMIC)
        return cc::type_is_compatible(c, cc::type_unatomic(c, a),
                                      cc::type_unatomic(c, b));
    /* an enum is compatible with its underlying type */
    if (x->kind == cc::AST_TYPE_ENUM && y->kind != cc::AST_TYPE_ENUM)
        return cc::type_is_compatible(c, x->base, b);
    if (y->kind == cc::AST_TYPE_ENUM && x->kind != cc::AST_TYPE_ENUM)
        return cc::type_is_compatible(c, a, y->base);
    if (x->kind != y->kind)
        return false;
    if (cc::type_kind_is_integer(x->kind) && x->n != y->n)
        return false;
    switch (x->kind) {
    case cc::AST_TYPE_POINTER:
        return (x->flags & cc::AST_TYPE_FLAG_BLOCK) ==
                   (y->flags & cc::AST_TYPE_FLAG_BLOCK) &&
               cc::type_is_compatible_qualified(c, x->base, y->base);
    case cc::AST_TYPE_ARRAY:
        if (!cc::type_is_compatible_qualified(c, x->base, y->base))
            return false;
        if ((x->flags | y->flags) & cc::AST_TYPE_FLAG_INCOMPLETE)
            return true;
        if ((x->flags | y->flags) & cc::AST_TYPE_FLAG_VLA) {
            /* A constant outer bound of an array of VLAs still participates
			 * in compatibility. Only genuinely variable bounds are ignored. */
            cc::Value xv, yv;
            uint64_t xn = cc::type_array_length(c, a),
                     yn = cc::type_array_length(c, b);

            if (x->flags & cc::AST_TYPE_FLAG_VLA) {
                if (!x->n || !cc::constant_eval(c, x->n, &xv) ||
                    xv.kind != cc::CC_VALUE_INTEGER || !xv.ice)
                    return true;
                xn = static_cast<uint64_t>(xv.i);
            }
            if (y->flags & cc::AST_TYPE_FLAG_VLA) {
                if (!y->n || !cc::constant_eval(c, y->n, &yv) ||
                    yv.kind != cc::CC_VALUE_INTEGER || !yv.ice)
                    return true;
                yn = static_cast<uint64_t>(yv.i);
            }
            return xn == yn;
        }
        return x->n == y->n && x->aux == y->aux;
    case cc::AST_TYPE_FUNCTION:
        if (!cc::type_is_compatible(c, x->base, y->base) ||
            AST_QUALIFIED_TYPE_QUALIFIERS(x->base) !=
                AST_QUALIFIED_TYPE_QUALIFIERS(y->base) ||
            x->ext != y->ext)
            return false; /* (ext: the x86-64 calling convention, ms_abi/sysv_abi) */
        if ((x->flags | y->flags) & cc::AST_TYPE_FLAG_NO_PROTOTYPE)
            return true;
        if (x->n != y->n || (x->flags & cc::AST_TYPE_FLAG_VARIADIC) !=
                                (y->flags & cc::AST_TYPE_FLAG_VARIADIC))
            return false;
        for (uint32_t i = 0; i < x->n; i++)
            if (!cc::type_is_compatible_parameter(c, c->params[x->aux + i],
                                                  c->params[y->aux + i]))
                return false;
        return true;
    default:
        return false;
    }
}

/* composite type of two compatible types (redeclarations, ?: on pointers) */
CC_PRIVATE cc::ast_qualified_type type_composite(cc::Context *c,
                                                 cc::ast_qualified_type a,
                                                 cc::ast_qualified_type b)
{
    const cc::ctype *x = AST_TYPE(c, a), *y = AST_TYPE(c, b);

    if ((x->flags & y->flags) & cc::AST_TYPE_FLAG_ATOMIC)
        return cc::type_qualify(
            c,
            cc::type_atomic(c,
                            cc::type_composite(c, cc::type_unatomic(c, a),
                                               cc::type_unatomic(c, b)),
                            0),
            AST_QUALIFIED_TYPE_QUALIFIERS(a));

    if (x->kind == cc::AST_TYPE_ARRAY && y->kind == cc::AST_TYPE_ARRAY) {
        cc::ast_qualified_type e = cc::type_composite(c, x->base, y->base);

        if (!(x->flags &
              (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA)))
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(
                    cc::type_array(c, e, cc::type_array_length(c, a), 0)),
                AST_QUALIFIED_TYPE_QUALIFIERS(a));
        if (!(y->flags &
              (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA)))
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(
                    cc::type_array(c, e, cc::type_array_length(c, b), 0)),
                AST_QUALIFIED_TYPE_QUALIFIERS(a));
        return a;
    }
    if (x->kind == cc::AST_TYPE_FUNCTION && y->kind == cc::AST_TYPE_FUNCTION) {
        if (x->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE)
            return b;
        return a;
    }
    if (x->kind == cc::AST_TYPE_POINTER && y->kind == cc::AST_TYPE_POINTER)
        return AST_QUALIFIED_TYPE(
            AST_QUALIFIED_TYPE_INDEX(
                cc::type_pointer(c, cc::type_composite(c, x->base, y->base))),
            AST_QUALIFIED_TYPE_QUALIFIERS(a));
    return a;
}

} // namespace cc
