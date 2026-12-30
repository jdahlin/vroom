/* vcc front end: types: interning, predicates, compatibility (C11 6.2.7) */
module;

#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
extern constexpr common::IndexedTable<BasicTypeLayout, AstTypePointer>
    basic_types = common::indexed_table<BasicTypeLayout, AstTypePointer>(
        {{AstTypeVoid, {.size = 1, .align = 1}},
         {AstTypeBool, {.size = 1, .align = 1}},
         {AstTypeChar, {.size = 1, .align = 1}},
         {AstTypeSignedChar, {.size = 1, .align = 1}},
         {AstTypeUnsignedChar, {.size = 1, .align = 1}},
         {AstTypeShort, {.size = 2, .align = 2}},
         {AstTypeUnsignedShort, {.size = 2, .align = 2}},
         {AstTypeInt, {.size = 4, .align = 4}},
         {AstTypeUnsignedInt, {.size = 4, .align = 4}},
         {AstTypeLong, {.size = 8, .align = 8}},
         {AstTypeUnsignedLong, {.size = 8, .align = 8}},
         {AstTypeLongLong, {.size = 8, .align = 8}},
         {AstTypeUnsignedLongLong, {.size = 8, .align = 8}},
         {AstTypeInt128, {.size = 16, .align = 16}},
         {AstTypeUint128, {.size = 16, .align = 16}},
         {AstTypeBfloat16, {.size = 2, .align = 2}},
         {AstTypeFloat16, {.size = 2, .align = 2}},
         {AstTypeFloat, {.size = 4, .align = 4}},
         {AstTypeDouble, {.size = 8, .align = 8}},
         {AstTypeLongDouble, {.size = 16, .align = 16}},
         {AstTypeFloat128, {.size = 16, .align = 16}}});
bool type_is_bitint(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);
    return k == AstTypeBitint || k == AstTypeUnsignedBitint;
}
bool type_is_integer(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);
    return type_kind_is_integer(k) || k == AstTypeEnum;
}
bool type_is_float(Context *c, AstQualifiedType t)
{
    return type_kind_is_float(type_kind(c, t));
}
bool type_is_arithmetic(Context *c, AstQualifiedType t)
{
    return type_is_integer(c, t) || type_is_float(c, t);
}
bool type_is_pointer(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypePointer;
}
bool type_is_scalar(Context *c, AstQualifiedType t)
{
    return type_is_arithmetic(c, t) || type_is_pointer(c, t);
}
bool type_is_void(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeVoid;
}
bool type_is_array(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeArray;
}
bool type_is_function(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeFunction;
}
bool type_is_record(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);
    return k == AstTypeStruct || k == AstTypeUnion;
}
bool type_is_vector(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeVector;
}
bool type_is_bool_vector(Context *c, AstQualifiedType t)
{
    return type_is_vector(c, t) &&
           type_kind(c, type_at(c, t)->base) == AstTypeBool;
}
/* initialized by a list of elements */
bool type_is_complex(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeStruct &&
           (c->types.tags[type_at(c, t)->aux].flags & AstRecordFlagComplex);
}
bool type_is_initializer_aggregate(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);
    return (k == AstTypeStruct && !type_is_complex(c, t)) ||
           k == AstTypeUnion || k == AstTypeArray || k == AstTypeVector;
}

AstQualifiedType canon(Context *c, AstQualifiedType t)
{
    return ast_qualified_type(type_at(c, t)->canon, ast_type_qualifiers(t));
}

bool type_is_signed(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);

    if (k == AstTypeEnum)
        return type_is_signed(c, type_at(c, t)->base);
    if (k == AstTypeChar)
        return !c->o->unsigned_char;
    return k == AstTypeSignedChar || k == AstTypeShort || k == AstTypeInt ||
           k == AstTypeLong || k == AstTypeLongLong || k == AstTypeInt128 ||
           k == AstTypeBitint;
}

uint32_t type_hash(const Ctype *t)
{
    uint64_t h = common::hash_combine(0, common::pair_key(t->base, t->n));
    h = common::hash_combine(h, common::pair_key(t->aux, t->align));
    return static_cast<uint32_t>(
        common::hash_combine(h, uint64_t{t->kind} | uint64_t{t->flags} << 8 |
                                    uint64_t{t->ext} << 16));
}

bool type_equal(const Ctype *a, const Ctype *b)
{
    return a->kind == b->kind && a->flags == b->flags && a->base == b->base &&
           a->n == b->n && a->aux == b->aux && a->align == b->align &&
           a->size == b->size && a->ext == b->ext;
}

/* intern a type (records and enums are created with cc_type_new) */
uint32_t type_intern(Context *c, const Ctype *t)
{
    if (c->dr_on) [[unlikely]]
        return replay_type_intern(c, t);
    auto [idx, added] =
        c->type_index.try_emplace(type_hash(t), c->types.nty, [&](uint32_t e) {
            return type_equal(&c->types.ty[e], t);
        });

    if (added) {
        c->types.nty++;
        c->types.ty[idx] = *t;
        if (!(t->flags & AstTypeFlagAligned))
            c->types.ty[idx].canon = idx;
    }
    return idx;
}

uint32_t type_new(Context *c, int kind)
{
    uint32_t idx = c->types.nty++;

    memset(&c->types.ty[idx], 0, sizeof(Ctype));
    c->types.ty[idx].kind = static_cast<uint8_t>(kind);
    c->types.ty[idx].canon = idx;
    if (c->dr_on) [[unlikely]]
        replay_type_new_log(
            c, idx); /* (frontend/cplusplus/c/replay.cpp: the type log) */
    return idx;
}

/* Bit-precise integers retain a storage kind for scalar lowering, but their
   precision makes them distinct from all standard integer types. */
AstQualifiedType type_bitint(Context *c, unsigned bits, bool unsign)
{
    if (bits > 128) {
        uint8_t selected = 0;
        if (unsign) {
            selected = AstTypeUnsignedBitint;
        } else {
            selected = AstTypeBitint;
        }
        Ctype t = {.kind = selected,
                   .align = 8,
                   .size = 8 * ((static_cast<uint64_t>(bits) + 63) / 64),
                   .n = bits};
        return ast_qualified_type(type_intern(c, &t), 0);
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
        kind = AstTypeSignedChar;
    } else if (size == 2) {
        kind = AstTypeShort;
    } else if (size == 4) {
        kind = AstTypeInt;
    } else if (size == 8) {
        kind = AstTypeLongLong;
    } else {
        kind = AstTypeInt128;
    }
    unsigned int selected_2 = 0;
    /* (WebAssembly, as clang: a wide one is aligned as long long) */
    if (size > 8 && (target_is_x86_64(c) || pp::target_is_wasm(c->o->target))) {
        selected_2 = 8;
    } else {
        selected_2 = size;
    }
    Ctype t = {.kind = static_cast<uint8_t>(kind + unsign),
               .align = selected_2,
               .size = size,
               .n = bits};

    return ast_qualified_type(type_intern(c, &t), 0);
}

unsigned type_integer_bits(Context *c, AstQualifiedType t)
{
    if (type_kind(c, t) == AstTypeEnum)
        return type_integer_bits(c, type_at(c, t)->base);
    if (type_kind_is_integer(type_kind(c, t)) &&
        !(type_at(c, t)->flags & AstTypeFlagAtomic) && type_at(c, t)->n)
        return type_at(c, t)->n;
    return static_cast<unsigned>(type_size(c, t)) * 8;
}

AstQualifiedType type_pointer(Context *c, AstQualifiedType base)
{
    uint32_t i = c->ptrc[base];

    /* the cache may be stale (a restored snapshot): the entry must still be the pointer */
    if (i >= c->ptr_lo && i < c->types.nty)
        [[likely]] { /* (ptr_lo: 1, or a recorded region's first type) */
        const Ctype *p = &c->types.ty[i];

        if (p->kind == AstTypePointer && !p->flags && !p->ext &&
            p->base == base &&
            p->align == pointer_size(c)) /* (ext: a C++ reference) */
            return ast_qualified_type(i, 0);
    }
    {
        Ctype t = {.kind = AstTypePointer,
                   .align = pointer_size(c),
                   .size = pointer_size(c),
                   .base = base};

        i = type_intern(c, &t);
        c->ptrc[base] = i;
        return ast_qualified_type(i, 0);
    }
}

AstQualifiedType type_array(Context *c, AstQualifiedType elem, uint64_t n,
                            int flags)
{
    const Ctype *e = type_at(c, elem);
    Ctype t = {.kind = AstTypeArray,
               .flags = static_cast<uint8_t>(flags),
               .align = e->align,
               .base = elem};

    if (!(flags & (AstTypeFlagIncomplete | AstTypeFlagVla))) {
        t.n = static_cast<uint32_t>(n);
        t.aux = static_cast<uint32_t>(n >> 32);
        t.size = e->size * n;
    }
    return ast_qualified_type(type_intern(c, &t), 0);
}

uint64_t type_array_length(Context *c, AstQualifiedType t)
{
    const Ctype *a = type_at(c, t);

    return a->n | static_cast<uint64_t>(a->aux) << 32;
}

AstQualifiedType type_vla(Context *c, AstQualifiedType elem, uint32_t sizenode)
{
    Ctype t = {.kind = AstTypeArray,
               .flags = AstTypeFlagVla,
               .align = type_at(c, elem)->align,
               .base = elem,
               .n = sizenode};

    return ast_qualified_type(type_intern(c, &t), 0);
}

uint32_t type_function_hash(AstQualifiedType ret, const AstQualifiedType *par,
                            uint32_t n, int flags)
{
    uint64_t h = common::hash_combine(
        common::pair_key(n, static_cast<uint32_t>(flags)), ret);

    for (auto type : common::vspan(par, n))
        h = common::hash_combine(h, type);
    return static_cast<uint32_t>(h);
}

/* function types have their own table: the key includes the parameter list */
/* add qualifiers; on an array type they belong to the element type (C11 6.7.3p9) */
AstQualifiedType type_qualify(Context *c, AstQualifiedType t, int q)
{
    const Ctype *x = type_at(c, t);

    if (!q)
        return t;
    if (x->kind == AstTypeArray) {
        AstQualifiedType e = type_qualify(c, x->base, q);

        if (x->flags & AstTypeFlagVla)
            return ast_qualified_type(ast_type_index(type_vla(c, e, x->n)),
                                      ast_type_qualifiers(t));
        return ast_qualified_type(
            ast_type_index(type_array(
                c, e,
                x->flags & AstTypeFlagIncomplete ? 0 : type_array_length(c, t),
                x->flags & AstTypeFlagIncomplete)),
            ast_type_qualifiers(t));
    }
    return ast_qualified_type(ast_type_index(t), ast_type_qualifiers(t) | q);
}

bool type_is_function(const Context *c, uint32_t x, AstQualifiedType ret,
                      const AstQualifiedType *par, uint32_t n, int flags)
{
    const Ctype *t = &c->types.ty[x];

    if (t->base != ret || t->n != n || (t->flags | t->ext << 8) != flags)
        return false;
    /* (short lists: no memcmp call) */
    const AstQualifiedType *parameters = &c->types.params[t->aux];
    uint32_t k = 0;
    while (k < n && parameters[k] == par[k])
        k++;
    return k == n;
}

AstQualifiedType type_function(Context *c, AstQualifiedType ret,
                               const AstQualifiedType *par, uint32_t n,
                               int flags)
{
    if (c->dr_on) [[unlikely]]
        return replay_type_function(c, ret, par, n, flags);
    auto [idx, added] = c->function_type_index.try_emplace(
        type_function_hash(ret, par, n, flags), c->types.nty,
        [&](uint32_t e) { return type_is_function(c, e, ret, par, n, flags); });

    if (added) {
        Ctype *t = &c->types.ty[type_new(c, AstTypeFunction)];

        t->flags = static_cast<uint8_t>(flags),
        t->ext = static_cast<uint16_t>(flags >> 8), t->base = ret, t->n = n,
        t->size = 1, t->align = 4;
        t->aux = c->types.nparams;
        if (n) /* par is NULL for an implicit or unprototyped function: memcpy(_, NULL, 0) is UB */
            memcpy(&c->types.params[c->types.nparams], par,
                   n * sizeof(AstQualifiedType));
        c->types.nparams += n;
    }
    return ast_qualified_type(idx, 0);
}

/*
 * t with the function type in it (t itself, or what a pointer points to, through pointers) given
 * x86-64 calling convention conv (CC_FNABI_*, 0: the target's own); 0 if t has no function type
 */
AstQualifiedType ty_fnabi(Context *c, AstQualifiedType t, int conv)
{
    const Ctype *x = type_at(c, t);

    if (x->kind == AstTypeFunction)
        return ast_qualified_type(
            ast_type_index(type_function(c, x->base, &c->types.params[x->aux],
                                         x->n, (x->flags & 0xff) | conv << 8)),
            ast_type_qualifiers(t));
    if (x->kind == AstTypePointer && !(x->flags & AstTypeFlagBlock)) {
        AstQualifiedType b = ty_fnabi(c, x->base, conv);

        if (b) {
            return ast_qualified_type(ast_type_index(type_pointer(c, b)),
                                      ast_type_qualifiers(t));
        }
        return 0;
    }
    return 0;
}

/* WebAssembly's __externref_t */
AstQualifiedType type_externref(Context *c)
{
    /* (the size is its VIR slot's: sizeof is an error) */
    const Ctype t = {.kind = AstTypeSveBuiltin,
                     .align = 8,
                     .size = 8,
                     .aux = port::intern_cstr("__externref_t")};
    return ast_qualified_type(type_intern(c, &t), 0);
}

bool type_is_externref(Context *c, AstQualifiedType t)
{
    return pp::target_is_wasm(c->o->target) &&
           type_kind(c, t) == AstTypeSveBuiltin;
}

/* GNU vector of total size bytes with elements elem */
AstQualifiedType type_vector(Context *c, AstQualifiedType elem, uint32_t size)
{
    const Ctype *e = type_at(c, elem);
    Ctype t = {.kind = AstTypeVector,
               .align =
                   vector_alignment(size, target_is_x86_64(c) ||
                                              pp::target_is_wasm(c->o->target)),
               .size = size,
               .base = ast_type_unqualified(elem)};

    if (e->size) {
        t.n = static_cast<uint32_t>(size / e->size);
    } else {
        t.n = 0;
    }
    return ast_qualified_type(type_intern(c, &t), 0);
}

/* aligned typedef variant: same type, other alignment */
AstQualifiedType type_aligned(Context *c, AstQualifiedType t, uint32_t align)
{
    Ctype v = *type_at(c, t);

    if (v.align == align && !(v.flags & AstTypeFlagAligned))
        return t;
    v.align = align;
    v.flags |= AstTypeFlagAligned;
    {
        uint32_t i = type_intern(c, &v);

        c->types.ty[i].canon = type_at(c, t)->canon;
        return ast_qualified_type(i, ast_type_qualifiers(t));
    }
}

/*
 * _Atomic(T): a type of its own (not compatible with T), laid out as clang
 * does: a size up to 16 bytes is rounded up to a power of 2, which is also
 * the alignment (_Atomic struct { char a[3]; } is 4/4).  n keeps T.
 */
AstQualifiedType type_atomic_of(Context *c, AstQualifiedType t)
{
    Ctype v = *type_at(c, t);

    v.flags = static_cast<uint8_t>((v.flags & ~AstTypeFlagAligned) |
                                   AstTypeFlagAtomic);
    v.n = ast_type_index(t);
    /* (an empty record's too: 1 byte) */
    if (v.size <= 16) {
        uint64_t s = 1;

        while (s < v.size)
            s <<= 1;
        v.size = s;
        v.align = static_cast<uint32_t>(s);
    }
    return ast_qualified_type(type_intern(c, &v), ast_type_qualifiers(t));
}

/* the same as written in C: an error for a type that cannot be atomic */
AstQualifiedType type_atomic(Context *c, AstQualifiedType t, uint32_t loc)
{
    const Ctype v = *type_at(c, t);

    if (v.flags & AstTypeFlagAtomic)
        return t;
    if (v.kind == AstTypeSveBuiltin) {
        report_error(c, loc, "_Atomic cannot be applied to sizeless type '%s'",
                     tyname(c, t));
        return t;
    }
    if (v.kind == AstTypeArray || v.kind == AstTypeFunction) {
        report_error(c, loc, "_Atomic cannot be applied to %s type '%s' ",
                     v.kind == AstTypeArray ? "array" : "function",
                     tyname(c, t));
        return t;
    }
    if (!type_complete(c, t)) {
        report_error(c, loc,
                     "_Atomic cannot be applied to incomplete type '%s' ",
                     tyname(c, t));
        report_forward_note(c, t);
        return t;
    }
    if (type_kind_is_integer(v.kind) && v.n) {
        report_error(c, loc, "_Atomic cannot be applied to integer type '%s' ",
                     tyname(c, t));
        return t;
    }
    if (v.kind == AstTypeVector) {
        report_error(c, loc, "_Atomic vector types are not supported by vcc");
        return t;
    }
    return type_atomic_of(c, t);
}

uint64_t type_size(Context *c, AstQualifiedType t)
{
    return type_at(c, t)->size;
}
uint32_t type_alignment(Context *c, AstQualifiedType t)
{
    return type_at(c, t)->align;
}

bool type_complete(Context *c, AstQualifiedType t)
{
    const Ctype *x = type_at(c, t);

    switch (x->kind) {
    case AstTypeVoid:
        return false;
    case AstTypeArray:
        return !(x->flags & AstTypeFlagIncomplete);
    case AstTypeStruct:
    case AstTypeUnion:
    case AstTypeEnum:
        return c->types.tags[x->aux].flags & AstRecordFlagComplete;
    default:
        return true;
    }
}

/* integer conversion rank */
int type_rank(Context *c, AstQualifiedType t)
{
    switch (type_kind(c, t)) {
    case AstTypeBool:
        return 1;
    case AstTypeChar:
    case AstTypeSignedChar:
    case AstTypeUnsignedChar:
        return 2;
    case AstTypeShort:
    case AstTypeUnsignedShort:
        return 3;
    case AstTypeInt:
    case AstTypeUnsignedInt:
        return 4;
    case AstTypeLong:
    case AstTypeUnsignedLong:
        return 5;
    case AstTypeLongLong:
    case AstTypeUnsignedLongLong:
        return 6;
    case AstTypeInt128:
    case AstTypeUint128:
        return 7;
    case AstTypeBitint:
    case AstTypeUnsignedBitint:
        return 8;
    case AstTypeEnum:
        return type_rank(c, type_at(c, t)->base);
    default:
        return 0;
    }
}

AstQualifiedType type_basic(int k)
{
    return ast_qualified_type(k, 0);
}

AstQualifiedType type_unsigned(Context *c, AstQualifiedType t)
{
    if (type_kind_is_integer(type_kind(c, t)) && type_at(c, t)->n &&
        !(type_at(c, t)->flags & AstTypeFlagAtomic))
        return type_bitint(c, type_at(c, t)->n, true);
    switch (type_kind(c, t)) {
    case AstTypeChar:
    case AstTypeSignedChar:
        return type_basic(AstTypeUnsignedChar);
    case AstTypeShort:
        return type_basic(AstTypeUnsignedShort);
    case AstTypeInt:
        return type_basic(AstTypeUnsignedInt);
    case AstTypeLong:
        return type_basic(AstTypeUnsignedLong);
    case AstTypeLongLong:
        return type_basic(AstTypeUnsignedLongLong);
    case AstTypeInt128:
        return type_basic(AstTypeUint128);
    case AstTypeEnum:
        return type_unsigned(c, type_at(c, t)->base);
    default:
        return ast_type_unqualified(t);
    }
}

/* the result of comparing vectors of type v: integers of the lane size, plain
   char for bytes (clang's, unsigned where the target's char is) */
AstQualifiedType type_vector_mask(Context *c, AstQualifiedType v)
{
    if (type_is_bool_vector(c, v))
        return ast_type_unqualified(v);
    auto es = static_cast<uint32_t>(type_at(c, type_at(c, v)->base)->size);
    int k = es == 1   ? AstTypeChar
            : es == 2 ? AstTypeShort
            : es == 4 ? AstTypeInt
            : es == 8 ? integer_64_kind(c, false)
                      : AstTypeInt128;

    return type_vector(c, type_basic(k),
                       static_cast<uint32_t>(type_at(c, v)->size));
}

/* integer promotion (bit-fields are handled by the caller) */
AstQualifiedType type_promote(Context *c, AstQualifiedType t)
{
    int k = type_kind(c, t);

    if (k == AstTypeEnum)
        return type_promote(c, type_at(c, t)->base);
    if (type_kind_is_integer(k) && !type_at(c, t)->n && type_rank(c, t) < 4)
        return type_basic(AstTypeInt);
    return ast_qualified_type(type_at(c, t)->canon, 0);
}

AstQualifiedType type_arithmetic_conversion(Context *c, AstQualifiedType a,
                                            AstQualifiedType b)
{
    int ka = 0, kb = 0;

    if (type_is_float(c, a) || type_is_float(c, b)) {
        if (type_is_float(c, a)) {
            ka = type_kind(c, a);
        } else {
            ka = 0;
        }
        if (type_is_float(c, b)) {
            kb = type_kind(c, b);
        } else {
            kb = 0;
        }
        int selected = 0;
        if (ka > kb) {
            selected = ka;
        } else {
            selected = kb;
        }
        return type_basic(selected);
    }
    a = type_promote(c, a);
    b = type_promote(c, b);
    if (a == b)
        return a;
    {
        bool sa = type_is_signed(c, a), sb = type_is_signed(c, b);
        int ra = type_rank(c, a), rb = type_rank(c, b);

        if (type_at(c, a)->n || type_at(c, b)->n) {
            ra = static_cast<int>(type_integer_bits(c, a)) * 16 +
                 (type_at(c, a)->n ? 0 : ra);
            rb = static_cast<int>(type_integer_bits(c, b)) * 16 +
                 (type_at(c, b)->n ? 0 : rb);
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
        if (sa && type_integer_bits(c, a) > type_integer_bits(c, b))
            return a;
        if (sb && type_integer_bits(c, b) > type_integer_bits(c, a))
            return b;
        AstQualifiedType selected_2 = 0;
        if (sa) {
            selected_2 = a;
        } else {
            selected_2 = b;
        }
        return type_unsigned(c, selected_2);
    }
}

static bool type_is_compatible_qualified(Context *c, AstQualifiedType a,
                                         AstQualifiedType b)
{
    return ast_type_qualifiers(a) == ast_type_qualifiers(b) &&
           type_is_compatible(c, a, b);
}

/* GNU transparent unions accept a member type in a function prototype.
   This does not make the union and that member compatible as object types. */
static bool type_is_compatible_parameter(Context *c, AstQualifiedType a,
                                         AstQualifiedType b)
{
    if (type_is_compatible(c, a, b))
        return true;
    const Ctype *x = type_at(c, canon(c, a)), *y = type_at(c, canon(c, b));
    if (x->kind == AstTypeUnion && y->kind == AstTypeUnion)
        return false;
    if (y->kind == AstTypeUnion) {
        x = y;
        b = a;
    }
    if (x->kind != AstTypeUnion || !(x->flags & AstTypeFlagTransparent))
        return false;
    const Tag *r = &c->types.tags[x->aux];
    for (const auto &entry : r->fields_range())
        if (type_is_compatible(c, entry.ty, b))
            return true;
    return false;
}

bool type_is_compatible(Context *c, AstQualifiedType a, AstQualifiedType b)
{
    const Ctype *x = nullptr, *y = nullptr;

    a = canon(c, a), b = canon(c, b);
    if (ast_type_index(a) == ast_type_index(b))
        return true;
    x = type_at(c, a), y = type_at(c, b);
    if ((x->flags ^ y->flags) & AstTypeFlagAtomic)
        return false;
    if (x->flags & AstTypeFlagAtomic)
        return type_is_compatible(c, type_unatomic(c, a), type_unatomic(c, b));
    /* an enum is compatible with its underlying type */
    if (x->kind == AstTypeEnum && y->kind != AstTypeEnum)
        return type_is_compatible(c, x->base, b);
    if (y->kind == AstTypeEnum && x->kind != AstTypeEnum)
        return type_is_compatible(c, a, y->base);
    if (x->kind != y->kind)
        return false;
    if (type_kind_is_integer(x->kind) && x->n != y->n)
        return false;
    switch (x->kind) {
    case AstTypePointer:
        return (x->flags & AstTypeFlagBlock) == (y->flags & AstTypeFlagBlock) &&
               type_is_compatible_qualified(c, x->base, y->base);
    case AstTypeArray:
        if (!type_is_compatible_qualified(c, x->base, y->base))
            return false;
        if ((x->flags | y->flags) & AstTypeFlagIncomplete)
            return true;
        if ((x->flags | y->flags) & AstTypeFlagVla) {
            /* A constant outer bound of an array of VLAs still participates
			 * in compatibility. Only genuinely variable bounds are ignored. */
            Value xv{}, yv{};
            uint64_t xn = type_array_length(c, a), yn = type_array_length(c, b);

            if (x->flags & AstTypeFlagVla) {
                if (!x->n || !constant_eval(c, x->n, &xv) ||
                    xv.kind != CcValueInteger || !xv.ice)
                    return true;
                xn = static_cast<uint64_t>(xv.i);
            }
            if (y->flags & AstTypeFlagVla) {
                if (!y->n || !constant_eval(c, y->n, &yv) ||
                    yv.kind != CcValueInteger || !yv.ice)
                    return true;
                yn = static_cast<uint64_t>(yv.i);
            }
            return xn == yn;
        }
        return x->n == y->n && x->aux == y->aux;
    case AstTypeFunction:
        if (!type_is_compatible(c, x->base, y->base) ||
            ast_type_qualifiers(x->base) != ast_type_qualifiers(y->base) ||
            x->ext != y->ext)
            return false; /* (ext: the x86-64 calling convention, ms_abi/sysv_abi) */
        if ((x->flags | y->flags) & AstTypeFlagNoPrototype)
            return true;
        if (x->n != y->n || (x->flags & AstTypeFlagVariadic) !=
                                (y->flags & AstTypeFlagVariadic))
            return false;
        for (uint32_t i = 0; i < x->n; i++)
            if (!type_is_compatible_parameter(c, c->types.params[x->aux + i],
                                              c->types.params[y->aux + i]))
                return false;
        return true;
    default:
        return false;
    }
}

/* composite type of two compatible types (redeclarations, ?: on pointers) */
AstQualifiedType type_composite(Context *c, AstQualifiedType a,
                                AstQualifiedType b)
{
    const Ctype *x = type_at(c, a), *y = type_at(c, b);

    if ((x->flags & y->flags) & AstTypeFlagAtomic)
        return type_qualify(c,
                            type_atomic(c,
                                        type_composite(c, type_unatomic(c, a),
                                                       type_unatomic(c, b)),
                                        0),
                            ast_type_qualifiers(a));

    if (x->kind == AstTypeArray && y->kind == AstTypeArray) {
        AstQualifiedType e = type_composite(c, x->base, y->base);

        if (!(x->flags & (AstTypeFlagIncomplete | AstTypeFlagVla)))
            return ast_qualified_type(
                ast_type_index(type_array(c, e, type_array_length(c, a), 0)),
                ast_type_qualifiers(a));
        if (!(y->flags & (AstTypeFlagIncomplete | AstTypeFlagVla)))
            return ast_qualified_type(
                ast_type_index(type_array(c, e, type_array_length(c, b), 0)),
                ast_type_qualifiers(a));
        return a;
    }
    if (x->kind == AstTypeFunction && y->kind == AstTypeFunction) {
        if (x->flags & AstTypeFlagNoPrototype)
            return b;
        return a;
    }
    if (x->kind == AstTypePointer && y->kind == AstTypePointer)
        return ast_qualified_type(ast_type_index(type_pointer(
                                      c, type_composite(c, x->base, y->base))),
                                  ast_type_qualifiers(a));
    return a;
}

} // namespace cc

} // extern "C++"
