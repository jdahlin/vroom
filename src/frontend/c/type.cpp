/* vcc front end: types: interning, predicates, compatibility (C11 6.2.7) */
#include "common/indexed-table.h"
#include "frontend/vector-layout.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
extern constexpr common::IndexedTable<cc::BasicTypeLayout, cc::AstTypePointer>
    basic_types =
        common::indexed_table<cc::BasicTypeLayout, cc::AstTypePointer>(
            {{cc::AstTypeVoid, {.size = 1, .align = 1}},
             {cc::AstTypeBool, {.size = 1, .align = 1}},
             {cc::AstTypeChar, {.size = 1, .align = 1}},
             {cc::AstTypeSignedChar, {.size = 1, .align = 1}},
             {cc::AstTypeUnsignedChar, {.size = 1, .align = 1}},
             {cc::AstTypeShort, {.size = 2, .align = 2}},
             {cc::AstTypeUnsignedShort, {.size = 2, .align = 2}},
             {cc::AstTypeInt, {.size = 4, .align = 4}},
             {cc::AstTypeUnsignedInt, {.size = 4, .align = 4}},
             {cc::AstTypeLong, {.size = 8, .align = 8}},
             {cc::AstTypeUnsignedLong, {.size = 8, .align = 8}},
             {cc::AstTypeLongLong, {.size = 8, .align = 8}},
             {cc::AstTypeUnsignedLongLong, {.size = 8, .align = 8}},
             {cc::AstTypeInt128, {.size = 16, .align = 16}},
             {cc::AstTypeUint128, {.size = 16, .align = 16}},
             {cc::AstTypeBfloat16, {.size = 2, .align = 2}},
             {cc::AstTypeFloat16, {.size = 2, .align = 2}},
             {cc::AstTypeFloat, {.size = 4, .align = 4}},
             {cc::AstTypeDouble, {.size = 8, .align = 8}},
             {cc::AstTypeLongDouble, {.size = 16, .align = 16}},
             {cc::AstTypeFloat128, {.size = 16, .align = 16}}});
CC_PRIVATE bool type_is_bitint(cc::Context *c, cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);
    return k == cc::AstTypeBitint || k == cc::AstTypeUnsignedBitint;
}
CC_PRIVATE bool type_is_integer(cc::Context *c, cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);
    return cc::type_kind_is_integer(k) || k == cc::AstTypeEnum;
}
CC_PRIVATE bool type_is_float(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::type_kind_is_float(AST_TYPE_KIND(c, t));
}
CC_PRIVATE bool type_is_arithmetic(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::type_is_integer(c, t) || cc::type_is_float(c, t);
}
CC_PRIVATE bool type_is_pointer(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE_KIND(c, t) == cc::AstTypePointer;
}
CC_PRIVATE bool type_is_scalar(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::type_is_arithmetic(c, t) || cc::type_is_pointer(c, t);
}
CC_PRIVATE bool type_is_void(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE_KIND(c, t) == cc::AstTypeVoid;
}
CC_PRIVATE bool type_is_array(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE_KIND(c, t) == cc::AstTypeArray;
}
CC_PRIVATE bool type_is_function(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE_KIND(c, t) == cc::AstTypeFunction;
}
CC_PRIVATE bool type_is_record(cc::Context *c, cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);
    return k == cc::AstTypeStruct || k == cc::AstTypeUnion;
}
CC_PRIVATE bool type_is_vector(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE_KIND(c, t) == cc::AstTypeVector;
}
CC_PRIVATE bool type_is_bool_vector(cc::Context *c, cc::AstQualifiedType t)
{
    return cc::type_is_vector(c, t) &&
           AST_TYPE_KIND(c, AST_TYPE(c, t)->base) == cc::AstTypeBool;
}
/* initialized by a list of elements */
CC_PRIVATE bool type_is_complex(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE_KIND(c, t) == cc::AstTypeStruct &&
           (c->types.tags[AST_TYPE(c, t)->aux].flags &
            cc::AstRecordFlagComplex);
}
CC_PRIVATE bool type_is_initializer_aggregate(cc::Context *c,
                                              cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);
    return (k == cc::AstTypeStruct && !cc::type_is_complex(c, t)) ||
           k == cc::AstTypeUnion || k == cc::AstTypeArray ||
           k == cc::AstTypeVector;
}

CC_PRIVATE cc::AstQualifiedType canon(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_QUALIFIED_TYPE(AST_TYPE(c, t)->canon,
                              AST_QUALIFIED_TYPE_QUALIFIERS(t));
}

CC_PRIVATE bool type_is_signed(cc::Context *c, cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);

    if (k == cc::AstTypeEnum)
        return cc::type_is_signed(c, AST_TYPE(c, t)->base);
    if (k == cc::AstTypeChar)
        return !c->o->unsigned_char;
    return k == cc::AstTypeSignedChar || k == cc::AstTypeShort ||
           k == cc::AstTypeInt || k == cc::AstTypeLong ||
           k == cc::AstTypeLongLong || k == cc::AstTypeInt128 ||
           k == cc::AstTypeBitint;
}

CC_PRIVATE uint32_t type_hash(const cc::Ctype *t)
{
    uint64_t h = static_cast<uint64_t>(t->kind) * 0x9E3779B97F4A7C15ull;

    h ^= t->base + 0x632BE59BD9B4E019ull + (h << 6) + (h >> 2);
    h ^= t->n + 0x8CB92BA72F3D8DD7ull + (h << 6) + (h >> 2);
    h ^= t->aux + static_cast<uint64_t>(t->flags) * 31 + t->align * 131 +
         static_cast<uint64_t>(t->ext) * 7919 + (h << 6) + (h >> 2);
    return static_cast<uint32_t>(h ^ (h >> 32));
}

static bool type_equal(const cc::Ctype *a, const cc::Ctype *b)
{
    return a->kind == b->kind && a->flags == b->flags && a->base == b->base &&
           a->n == b->n && a->aux == b->aux && a->align == b->align &&
           a->size == b->size && a->ext == b->ext;
}

/* intern a type (records and enums are created with cc_type_new) */
CC_PRIVATE uint32_t type_intern(cc::Context *c, const cc::Ctype *t)
{
    uint32_t h = cc::type_hash(t), m = c->tyhcap - 1;

    for (uint32_t i = h & m;; i = (i + 1) & m) {
        uint32_t e = c->tyhash[i];

        if (!e) {
            uint32_t idx = 0;

            if (c->dr_on) [[unlikely]]
                return cc::replay_type_intern(
                    c, t); /* (a region's own table: first use of t in it) */
            idx = c->types.nty++;

            c->types.ty[idx] = *t;
            if (!(t->flags & cc::AstTypeFlagAligned))
                c->types.ty[idx].canon = idx;
            c->tyhash[i] = idx;
            if (c->types.nty * 2 > c->tyhcap) { /* grow */
                uint32_t ncap = c->tyhcap * 2,
                         *nh = static_cast<uint32_t *>(
                             cc::heap_allocate(c, ncap * sizeof(uint32_t)));

                memset(nh, 0, ncap * sizeof(uint32_t));
                for (auto entry : common::vspan(c->tyhash, c->tyhcap)) {
                    uint32_t x = entry, k = 0;

                    if (!x)
                        continue;
                    for (k = cc::type_hash(&c->types.ty[x]) & (ncap - 1); nh[k];
                         k = (k + 1) & (ncap - 1))
                        ;
                    nh[k] = x;
                }
                c->tyhash = nh;
                c->tyhcap = ncap;
            }
            return idx;
        }
        if (cc::type_equal(&c->types.ty[e], t)) {
            return e;
        }
    }
}

CC_PRIVATE uint32_t type_new(cc::Context *c, int kind)
{
    uint32_t idx = c->types.nty++;

    memset(&c->types.ty[idx], 0, sizeof(cc::Ctype));
    c->types.ty[idx].kind = static_cast<uint8_t>(kind);
    c->types.ty[idx].canon = idx;
    if (c->dr_on) [[unlikely]]
        cc::replay_type_new_log(
            c, idx); /* (frontend/c/replay.cpp: the type log) */
    return idx;
}

/* Bit-precise integers retain a storage kind for scalar lowering, but their
   precision makes them distinct from all standard integer types. */
CC_PRIVATE cc::AstQualifiedType type_bitint(cc::Context *c, unsigned bits,
                                            bool unsign)
{
    if (bits > 128) {
        uint8_t selected = 0;
        if (unsign) {
            selected = cc::AstTypeUnsignedBitint;
        } else {
            selected = cc::AstTypeBitint;
        }
        cc::Ctype t = {.kind = selected,
                       .align = 8,
                       .size = 8 * ((static_cast<uint64_t>(bits) + 63) / 64),
                       .n = bits};
        return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
    }
    unsigned size = 0;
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
    int kind = 0;
    if (size == 1) {
        kind = cc::AstTypeSignedChar;
    } else if (size == 2) {
        kind = cc::AstTypeShort;
    } else if (size == 4) {
        kind = cc::AstTypeInt;
    } else if (size == 8) {
        kind = cc::AstTypeLongLong;
    } else {
        kind = cc::AstTypeInt128;
    }
    unsigned int selected_2 = 0;
    if (size > 8 && CC_X86_64(c)) {
        selected_2 = 8;
    } else {
        selected_2 = size;
    }
    cc::Ctype t = {.kind = static_cast<uint8_t>(kind + unsign),
                   .align = selected_2,
                   .size = size,
                   .n = bits};

    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

CC_PRIVATE unsigned type_integer_bits(cc::Context *c, cc::AstQualifiedType t)
{
    if (AST_TYPE_KIND(c, t) == cc::AstTypeEnum)
        return cc::type_integer_bits(c, AST_TYPE(c, t)->base);
    if (cc::type_kind_is_integer(AST_TYPE_KIND(c, t)) &&
        !(AST_TYPE(c, t)->flags & cc::AstTypeFlagAtomic) && AST_TYPE(c, t)->n)
        return AST_TYPE(c, t)->n;
    return static_cast<unsigned>(cc::type_size(c, t)) * 8;
}

CC_PRIVATE cc::AstQualifiedType type_pointer(cc::Context *c,
                                             cc::AstQualifiedType base)
{
    uint32_t i = c->ptrc[base];

    /* the cache may be stale (a restored snapshot): the entry must still be the pointer */
    if (i >= c->ptr_lo && i < c->types.nty)
        [[likely]] { /* (ptr_lo: 1, or a recorded region's first type) */
        const cc::Ctype *p = &c->types.ty[i];

        if (p->kind == cc::AstTypePointer && !p->flags && !p->ext &&
            p->base == base &&
            p->align == CC_PTRSIZE(c)) /* (ext: a C++ reference) */
            return AST_QUALIFIED_TYPE(i, 0);
    }
    {
        cc::Ctype t = {.kind = cc::AstTypePointer,
                       .align = CC_PTRSIZE(c),
                       .size = CC_PTRSIZE(c),
                       .base = base};

        i = cc::type_intern(c, &t);
        c->ptrc[base] = i;
        return AST_QUALIFIED_TYPE(i, 0);
    }
}

CC_PRIVATE cc::AstQualifiedType
type_array(cc::Context *c, cc::AstQualifiedType elem, uint64_t n, int flags)
{
    const cc::Ctype *e = AST_TYPE(c, elem);
    cc::Ctype t = {.kind = cc::AstTypeArray,
                   .flags = static_cast<uint8_t>(flags),
                   .align = e->align,
                   .base = elem};

    if (!(flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla))) {
        t.n = static_cast<uint32_t>(n);
        t.aux = static_cast<uint32_t>(n >> 32);
        t.size = e->size * n;
    }
    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

CC_PRIVATE uint64_t type_array_length(cc::Context *c, cc::AstQualifiedType t)
{
    const cc::Ctype *a = AST_TYPE(c, t);

    return a->n | static_cast<uint64_t>(a->aux) << 32;
}

CC_PRIVATE cc::AstQualifiedType
type_vla(cc::Context *c, cc::AstQualifiedType elem, uint32_t sizenode)
{
    cc::Ctype t = {.kind = cc::AstTypeArray,
                   .flags = cc::AstTypeFlagVla,
                   .align = AST_TYPE(c, elem)->align,
                   .base = elem,
                   .n = sizenode};

    return AST_QUALIFIED_TYPE(cc::type_intern(c, &t), 0);
}

CC_PRIVATE uint32_t type_function_hash(cc::AstQualifiedType ret,
                                       const cc::AstQualifiedType *par,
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
CC_PRIVATE cc::AstQualifiedType type_qualify(cc::Context *c,
                                             cc::AstQualifiedType t, int q)
{
    const cc::Ctype *x = AST_TYPE(c, t);

    if (!q)
        return t;
    if (x->kind == cc::AstTypeArray) {
        cc::AstQualifiedType e = cc::type_qualify(c, x->base, q);

        if (x->flags & cc::AstTypeFlagVla)
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(cc::type_vla(c, e, x->n)),
                AST_QUALIFIED_TYPE_QUALIFIERS(t));
        return AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(cc::type_array(
                                      c, e,
                                      x->flags & cc::AstTypeFlagIncomplete
                                          ? 0
                                          : cc::type_array_length(c, t),
                                      x->flags & cc::AstTypeFlagIncomplete)),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(t));
    }
    return AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(t),
                              AST_QUALIFIED_TYPE_QUALIFIERS(t) |
                                  (cc::AstQualifiedType)q);
}

CC_PRIVATE cc::AstQualifiedType type_function(cc::Context *c,
                                              cc::AstQualifiedType ret,
                                              const cc::AstQualifiedType *par,
                                              uint32_t n, int flags)
{
    uint32_t m = c->fnhcap - 1;

    for (uint32_t i = cc::type_function_hash(ret, par, n, flags) & m;;
         i = (i + 1) & m) {
        uint32_t e = c->fnhash[i];

        if (!e) {
            uint32_t idx = 0;

            if (c->dr_on) [[unlikely]]
                return cc::replay_type_function(
                    c, ret, par, n,
                    flags); /* (a region's own table: first use) */
            idx = cc::type_new(c, cc::AstTypeFunction);
            cc::Ctype *t = &c->types.ty[idx];

            t->flags = static_cast<uint8_t>(flags),
            t->ext = static_cast<uint16_t>(flags >> 8), t->base = ret, t->n = n,
            t->size = 1, t->align = 4;
            t->aux = c->types.nparams;
            if (n) /* par is NULL for an implicit or unprototyped function: memcpy(_, NULL, 0) is UB */
                memcpy(&c->types.params[c->types.nparams], par,
                       n * sizeof(cc::AstQualifiedType));
            c->types.nparams += n;
            c->fnhash[i] = idx;
            if (++c->nfn * 2 > c->fnhcap) {
                uint32_t ncap = c->fnhcap * 2,
                         *nh = static_cast<uint32_t *>(
                             cc::heap_allocate(c, ncap * sizeof(uint32_t)));

                memset(nh, 0, ncap * sizeof(uint32_t));
                for (auto entry : common::vspan(c->fnhash, c->fnhcap)) {
                    uint32_t x = entry, k = 0;
                    const cc::Ctype *f = &c->types.ty[x];

                    if (!x)
                        continue;
                    for (k = cc::type_function_hash(
                                 f->base, &c->types.params[f->aux], f->n,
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
            const cc::Ctype *x = &c->types.ty[e];

            if (x->base == ret && x->n == n &&
                (x->flags | x->ext << 8) == flags) {
                const cc::AstQualifiedType *xp =
                    &c->types
                         .params[x->aux]; /* (short lists: no memcmp call) */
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
CC_PRIVATE cc::AstQualifiedType ty_fnabi(cc::Context *c, cc::AstQualifiedType t,
                                         int conv)
{
    const cc::Ctype *x = AST_TYPE(c, t);

    if (x->kind == cc::AstTypeFunction)
        return AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(cc::type_function(
                                      c, x->base, &c->types.params[x->aux],
                                      x->n, (x->flags & 0xff) | conv << 8)),
                                  AST_QUALIFIED_TYPE_QUALIFIERS(t));
    if (x->kind == cc::AstTypePointer && !(x->flags & cc::AstTypeFlagBlock)) {
        cc::AstQualifiedType b = cc::ty_fnabi(c, x->base, conv);

        if (b) {
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(cc::type_pointer(c, b)),
                AST_QUALIFIED_TYPE_QUALIFIERS(t));
        }
        return 0;
    }
    return 0;
}

/* GNU vector of total size bytes with elements elem */
CC_PRIVATE cc::AstQualifiedType
type_vector(cc::Context *c, cc::AstQualifiedType elem, uint32_t size)
{
    const cc::Ctype *e = AST_TYPE(c, elem);
    cc::Ctype t = {.kind = cc::AstTypeVector,
                   .align = vector_alignment(size, CC_X86_64(c)),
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
CC_PRIVATE cc::AstQualifiedType
type_aligned(cc::Context *c, cc::AstQualifiedType t, uint32_t align)
{
    cc::Ctype v = *AST_TYPE(c, t);

    if (v.align == align && !(v.flags & cc::AstTypeFlagAligned))
        return t;
    v.align = align;
    v.flags |= cc::AstTypeFlagAligned;
    {
        uint32_t i = cc::type_intern(c, &v);

        c->types.ty[i].canon = AST_TYPE(c, t)->canon;
        return AST_QUALIFIED_TYPE(i, AST_QUALIFIED_TYPE_QUALIFIERS(t));
    }
}

/*
 * _Atomic(AST_TYPE): a type of its own (not compatible with AST_TYPE), laid out as clang
 * does: a size up to 16 bytes is rounded up to a power of 2, which is also
 * the alignment (_Atomic struct { char a[3]; } is 4/4).  n keeps AST_TYPE.
 */
CC_PRIVATE cc::AstQualifiedType
type_atomic(cc::Context *c, cc::AstQualifiedType t, uint32_t loc)
{
    cc::Ctype v = *AST_TYPE(c, t);

    if (v.flags & cc::AstTypeFlagAtomic)
        return t;
    if (v.kind == cc::AstTypeSveBuiltin) {
        cc::report_error(c, loc,
                         "_Atomic cannot be applied to sizeless type '%s'",
                         cc::tyname(c, t));
        return t;
    }
    if (v.kind == cc::AstTypeArray || v.kind == cc::AstTypeFunction) {
        cc::report_error(c, loc, "_Atomic cannot be applied to %s type '%s' ",
                         v.kind == cc::AstTypeArray ? "array" : "function",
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
    if (v.kind == cc::AstTypeVector) {
        cc::report_error(c, loc,
                         "_Atomic vector types are not supported by vcc");
        return t;
    }
    v.flags = static_cast<uint8_t>((v.flags & ~cc::AstTypeFlagAligned) |
                                   cc::AstTypeFlagAtomic);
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

CC_PRIVATE uint64_t type_size(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE(c, t)->size;
}
CC_PRIVATE uint32_t type_alignment(cc::Context *c, cc::AstQualifiedType t)
{
    return AST_TYPE(c, t)->align;
}

CC_PRIVATE bool type_complete(cc::Context *c, cc::AstQualifiedType t)
{
    const cc::Ctype *x = AST_TYPE(c, t);

    switch (x->kind) {
    case cc::AstTypeVoid:
        return false;
    case cc::AstTypeArray:
        return !(x->flags & cc::AstTypeFlagIncomplete);
    case cc::AstTypeStruct:
    case cc::AstTypeUnion:
    case cc::AstTypeEnum:
        return c->types.tags[x->aux].flags & cc::AstRecordFlagComplete;
    default:
        return true;
    }
}

/* integer conversion rank */
CC_PRIVATE int type_rank(cc::Context *c, cc::AstQualifiedType t)
{
    switch (AST_TYPE_KIND(c, t)) {
    case cc::AstTypeBool:
        return 1;
    case cc::AstTypeChar:
    case cc::AstTypeSignedChar:
    case cc::AstTypeUnsignedChar:
        return 2;
    case cc::AstTypeShort:
    case cc::AstTypeUnsignedShort:
        return 3;
    case cc::AstTypeInt:
    case cc::AstTypeUnsignedInt:
        return 4;
    case cc::AstTypeLong:
    case cc::AstTypeUnsignedLong:
        return 5;
    case cc::AstTypeLongLong:
    case cc::AstTypeUnsignedLongLong:
        return 6;
    case cc::AstTypeInt128:
    case cc::AstTypeUint128:
        return 7;
    case cc::AstTypeBitint:
    case cc::AstTypeUnsignedBitint:
        return 8;
    case cc::AstTypeEnum:
        return cc::type_rank(c, AST_TYPE(c, t)->base);
    default:
        return 0;
    }
}

CC_PRIVATE cc::AstQualifiedType type_basic(int k)
{
    return AST_QUALIFIED_TYPE(k, 0);
}

CC_PRIVATE cc::AstQualifiedType type_unsigned(cc::Context *c,
                                              cc::AstQualifiedType t)
{
    if (cc::type_kind_is_integer(AST_TYPE_KIND(c, t)) && AST_TYPE(c, t)->n &&
        !(AST_TYPE(c, t)->flags & cc::AstTypeFlagAtomic))
        return cc::type_bitint(c, AST_TYPE(c, t)->n, true);
    switch (AST_TYPE_KIND(c, t)) {
    case cc::AstTypeChar:
    case cc::AstTypeSignedChar:
        return cc::type_basic(cc::AstTypeUnsignedChar);
    case cc::AstTypeShort:
        return cc::type_basic(cc::AstTypeUnsignedShort);
    case cc::AstTypeInt:
        return cc::type_basic(cc::AstTypeUnsignedInt);
    case cc::AstTypeLong:
        return cc::type_basic(cc::AstTypeUnsignedLong);
    case cc::AstTypeLongLong:
        return cc::type_basic(cc::AstTypeUnsignedLongLong);
    case cc::AstTypeInt128:
        return cc::type_basic(cc::AstTypeUint128);
    case cc::AstTypeEnum:
        return cc::type_unsigned(c, AST_TYPE(c, t)->base);
    default:
        return AST_QUALIFIED_TYPE_UNQUALIFIED(t);
    }
}

/* the result of comparing vectors of type v: integers of the lane size, plain
   char for bytes (clang's, unsigned where the target's char is) */
CC_PRIVATE cc::AstQualifiedType type_vector_mask(cc::Context *c,
                                                 cc::AstQualifiedType v)
{
    if (cc::type_is_bool_vector(c, v))
        return AST_QUALIFIED_TYPE_UNQUALIFIED(v);
    auto es = static_cast<uint32_t>(AST_TYPE(c, AST_TYPE(c, v)->base)->size);
    int k = es == 1   ? cc::AstTypeChar
            : es == 2 ? cc::AstTypeShort
            : es == 4 ? cc::AstTypeInt
            : es == 8 ? CC_I64(c, false)
                      : cc::AstTypeInt128;

    return cc::type_vector(c, cc::type_basic(k),
                           static_cast<uint32_t>(AST_TYPE(c, v)->size));
}

/* integer promotion (bit-fields are handled by the caller) */
CC_PRIVATE cc::AstQualifiedType type_promote(cc::Context *c,
                                             cc::AstQualifiedType t)
{
    int k = AST_TYPE_KIND(c, t);

    if (k == cc::AstTypeEnum)
        return cc::type_promote(c, AST_TYPE(c, t)->base);
    if (cc::type_kind_is_integer(k) && !AST_TYPE(c, t)->n &&
        cc::type_rank(c, t) < 4)
        return cc::type_basic(cc::AstTypeInt);
    return AST_QUALIFIED_TYPE(AST_TYPE(c, t)->canon, 0);
}

CC_PRIVATE cc::AstQualifiedType
type_arithmetic_conversion(cc::Context *c, cc::AstQualifiedType a,
                           cc::AstQualifiedType b)
{
    int ka = 0, kb = 0;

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
        int selected = 0;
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
            }
            return b;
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
        cc::AstQualifiedType selected_2 = 0;
        if (sa) {
            selected_2 = a;
        } else {
            selected_2 = b;
        }
        return cc::type_unsigned(c, selected_2);
    }
}

static bool type_is_compatible_qualified(cc::Context *c, cc::AstQualifiedType a,
                                         cc::AstQualifiedType b)
{
    return AST_QUALIFIED_TYPE_QUALIFIERS(a) ==
               AST_QUALIFIED_TYPE_QUALIFIERS(b) &&
           cc::type_is_compatible(c, a, b);
}

/* GNU transparent unions accept a member type in a function prototype.
   This does not make the union and that member compatible as object types. */
static bool type_is_compatible_parameter(cc::Context *c, cc::AstQualifiedType a,
                                         cc::AstQualifiedType b)
{
    if (cc::type_is_compatible(c, a, b))
        return true;
    const cc::Ctype *x = AST_TYPE(c, cc::canon(c, a)),
                    *y = AST_TYPE(c, cc::canon(c, b));
    if (x->kind == cc::AstTypeUnion && y->kind == cc::AstTypeUnion)
        return false;
    if (y->kind == cc::AstTypeUnion) {
        x = y;
        b = a;
    }
    if (x->kind != cc::AstTypeUnion || !(x->flags & cc::AstTypeFlagTransparent))
        return false;
    const cc::Tag *r = &c->types.tags[x->aux];
    for (const auto &entry : r->fields_range())
        if (cc::type_is_compatible(c, entry.ty, b))
            return true;
    return false;
}

CC_PRIVATE bool type_is_compatible(cc::Context *c, cc::AstQualifiedType a,
                                   cc::AstQualifiedType b)
{
    const cc::Ctype *x = nullptr, *y = nullptr;

    a = cc::canon(c, a), b = cc::canon(c, b);
    if (AST_QUALIFIED_TYPE_INDEX(a) == AST_QUALIFIED_TYPE_INDEX(b))
        return true;
    x = AST_TYPE(c, a), y = AST_TYPE(c, b);
    if ((x->flags ^ y->flags) & cc::AstTypeFlagAtomic)
        return false;
    if (x->flags & cc::AstTypeFlagAtomic)
        return cc::type_is_compatible(c, cc::type_unatomic(c, a),
                                      cc::type_unatomic(c, b));
    /* an enum is compatible with its underlying type */
    if (x->kind == cc::AstTypeEnum && y->kind != cc::AstTypeEnum)
        return cc::type_is_compatible(c, x->base, b);
    if (y->kind == cc::AstTypeEnum && x->kind != cc::AstTypeEnum)
        return cc::type_is_compatible(c, a, y->base);
    if (x->kind != y->kind)
        return false;
    if (cc::type_kind_is_integer(x->kind) && x->n != y->n)
        return false;
    switch (x->kind) {
    case cc::AstTypePointer:
        return (x->flags & cc::AstTypeFlagBlock) ==
                   (y->flags & cc::AstTypeFlagBlock) &&
               cc::type_is_compatible_qualified(c, x->base, y->base);
    case cc::AstTypeArray:
        if (!cc::type_is_compatible_qualified(c, x->base, y->base))
            return false;
        if ((x->flags | y->flags) & cc::AstTypeFlagIncomplete)
            return true;
        if ((x->flags | y->flags) & cc::AstTypeFlagVla) {
            /* A constant outer bound of an array of VLAs still participates
			 * in compatibility. Only genuinely variable bounds are ignored. */
            cc::Value xv, yv;
            uint64_t xn = cc::type_array_length(c, a),
                     yn = cc::type_array_length(c, b);

            if (x->flags & cc::AstTypeFlagVla) {
                if (!x->n || !cc::constant_eval(c, x->n, &xv) ||
                    xv.kind != cc::CcValueInteger || !xv.ice)
                    return true;
                xn = static_cast<uint64_t>(xv.i);
            }
            if (y->flags & cc::AstTypeFlagVla) {
                if (!y->n || !cc::constant_eval(c, y->n, &yv) ||
                    yv.kind != cc::CcValueInteger || !yv.ice)
                    return true;
                yn = static_cast<uint64_t>(yv.i);
            }
            return xn == yn;
        }
        return x->n == y->n && x->aux == y->aux;
    case cc::AstTypeFunction:
        if (!cc::type_is_compatible(c, x->base, y->base) ||
            AST_QUALIFIED_TYPE_QUALIFIERS(x->base) !=
                AST_QUALIFIED_TYPE_QUALIFIERS(y->base) ||
            x->ext != y->ext)
            return false; /* (ext: the x86-64 calling convention, ms_abi/sysv_abi) */
        if ((x->flags | y->flags) & cc::AstTypeFlagNoPrototype)
            return true;
        if (x->n != y->n || (x->flags & cc::AstTypeFlagVariadic) !=
                                (y->flags & cc::AstTypeFlagVariadic))
            return false;
        for (uint32_t i = 0; i < x->n; i++)
            if (!cc::type_is_compatible_parameter(c,
                                                  c->types.params[x->aux + i],
                                                  c->types.params[y->aux + i]))
                return false;
        return true;
    default:
        return false;
    }
}

/* composite type of two compatible types (redeclarations, ?: on pointers) */
CC_PRIVATE cc::AstQualifiedType
type_composite(cc::Context *c, cc::AstQualifiedType a, cc::AstQualifiedType b)
{
    const cc::Ctype *x = AST_TYPE(c, a), *y = AST_TYPE(c, b);

    if ((x->flags & y->flags) & cc::AstTypeFlagAtomic)
        return cc::type_qualify(
            c,
            cc::type_atomic(c,
                            cc::type_composite(c, cc::type_unatomic(c, a),
                                               cc::type_unatomic(c, b)),
                            0),
            AST_QUALIFIED_TYPE_QUALIFIERS(a));

    if (x->kind == cc::AstTypeArray && y->kind == cc::AstTypeArray) {
        cc::AstQualifiedType e = cc::type_composite(c, x->base, y->base);

        if (!(x->flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla)))
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(
                    cc::type_array(c, e, cc::type_array_length(c, a), 0)),
                AST_QUALIFIED_TYPE_QUALIFIERS(a));
        if (!(y->flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla)))
            return AST_QUALIFIED_TYPE(
                AST_QUALIFIED_TYPE_INDEX(
                    cc::type_array(c, e, cc::type_array_length(c, b), 0)),
                AST_QUALIFIED_TYPE_QUALIFIERS(a));
        return a;
    }
    if (x->kind == cc::AstTypeFunction && y->kind == cc::AstTypeFunction) {
        if (x->flags & cc::AstTypeFlagNoPrototype)
            return b;
        return a;
    }
    if (x->kind == cc::AstTypePointer && y->kind == cc::AstTypePointer)
        return AST_QUALIFIED_TYPE(
            AST_QUALIFIED_TYPE_INDEX(
                cc::type_pointer(c, cc::type_composite(c, x->base, y->base))),
            AST_QUALIFIED_TYPE_QUALIFIERS(a));
    return a;
}

} // namespace cc
