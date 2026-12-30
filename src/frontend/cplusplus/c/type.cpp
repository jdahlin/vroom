/* vcc front end: types: interning, predicates, compatibility (C11 6.2.7) */
module;

#include <algorithm>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
extern constexpr common::IndexedTable<BasicTypeLayout, AstBasicTypeCount>
    basic_types = common::indexed_table<BasicTypeLayout, AstBasicTypeCount>(
        {{AstTypeKind::Void, {.size = 1, .align = 1}},
         {AstTypeKind::Bool, {.size = 1, .align = 1}},
         {AstTypeKind::Char, {.size = 1, .align = 1}},
         {AstTypeKind::SignedChar, {.size = 1, .align = 1}},
         {AstTypeKind::UnsignedChar, {.size = 1, .align = 1}},
         {AstTypeKind::Short, {.size = 2, .align = 2}},
         {AstTypeKind::UnsignedShort, {.size = 2, .align = 2}},
         {AstTypeKind::Int, {.size = 4, .align = 4}},
         {AstTypeKind::UnsignedInt, {.size = 4, .align = 4}},
         {AstTypeKind::Long, {.size = 8, .align = 8}},
         {AstTypeKind::UnsignedLong, {.size = 8, .align = 8}},
         {AstTypeKind::LongLong, {.size = 8, .align = 8}},
         {AstTypeKind::UnsignedLongLong, {.size = 8, .align = 8}},
         {AstTypeKind::Int128, {.size = 16, .align = 16}},
         {AstTypeKind::Uint128, {.size = 16, .align = 16}},
         {AstTypeKind::Bfloat16, {.size = 2, .align = 2}},
         {AstTypeKind::Float16, {.size = 2, .align = 2}},
         {AstTypeKind::Float, {.size = 4, .align = 4}},
         {AstTypeKind::Double, {.size = 8, .align = 8}},
         {AstTypeKind::LongDouble, {.size = 16, .align = 16}},
         {AstTypeKind::Float128, {.size = 16, .align = 16}}});
bool type_is_bitint(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);
    return k == AstTypeKind::Bitint || k == AstTypeKind::UnsignedBitint;
}
bool type_is_integer(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);
    return type_kind_is_integer(k) || k == AstTypeKind::Enum;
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
    return type_kind(c, t) == AstTypeKind::Pointer;
}
bool type_is_scalar(Context *c, AstQualifiedType t)
{
    return type_is_arithmetic(c, t) || type_is_pointer(c, t);
}
bool type_is_void(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeKind::Void;
}
bool type_is_array(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeKind::Array;
}
bool type_is_function(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeKind::Function;
}
bool type_is_record(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);
    return k == AstTypeKind::Struct || k == AstTypeKind::Union;
}
bool type_is_vector(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeKind::Vector;
}
bool type_is_bool_vector(Context *c, AstQualifiedType t)
{
    return type_is_vector(c, t) &&
           type_kind(c, type_at(c, t)->base) == AstTypeKind::Bool;
}
/* initialized by a list of elements */
bool type_is_complex(Context *c, AstQualifiedType t)
{
    return type_kind(c, t) == AstTypeKind::Struct &&
           (c->types.tags[type_at(c, t)->aux].flags & AstRecordFlagComplex);
}
bool type_is_initializer_aggregate(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);
    return (k == AstTypeKind::Struct && !type_is_complex(c, t)) ||
           k == AstTypeKind::Union || k == AstTypeKind::Array ||
           k == AstTypeKind::Vector;
}

AstQualifiedType canon(Context *c, AstQualifiedType t)
{
    return ast_qualified_type(type_at(c, t)->canon, ast_type_qualifiers(t));
}

bool type_is_signed(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);

    if (k == AstTypeKind::Enum)
        return type_is_signed(c, type_at(c, t)->base);
    if (k == AstTypeKind::Char)
        return !c->o->unsigned_char;
    return k == AstTypeKind::SignedChar || k == AstTypeKind::Short ||
           k == AstTypeKind::Int || k == AstTypeKind::Long ||
           k == AstTypeKind::LongLong || k == AstTypeKind::Int128 ||
           k == AstTypeKind::Bitint;
}

uint32_t type_hash(const Ctype *t)
{
    uint64_t h = common::hash_combine(0, common::pair_key(t->base, t->n));
    h = common::hash_combine(h, common::pair_key(t->aux, t->align));
    return static_cast<uint32_t>(common::hash_combine(
        h, static_cast<uint64_t>(t->kind) | uint64_t{t->flags} << 8 |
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

uint32_t type_new(Context *c, AstTypeKind kind)
{
    uint32_t idx = c->types.nty++;

    memset(&c->types.ty[idx], 0, sizeof(Ctype));
    c->types.ty[idx].kind = kind;
    c->types.ty[idx].canon = idx;
    if (c->dr_on) [[unlikely]]
        replay_type_new_log(
            c, idx); /* (frontend/cplusplus/c/replay.cpp: the type log) */
    return idx;
}

/* Bit-precise integers retain a storage kind for scalar lowering, but their
   precision makes them distinct from all standard integer types. */
AstQualifiedType type_bitint(Context *c, uint32_t bits, bool unsign)
{
    if (bits > 128) {
        Ctype t = {.kind = unsign ? AstTypeKind::UnsignedBitint
                                  : AstTypeKind::Bitint,
                   .align = 8,
                   .size = 8 * ((static_cast<uint64_t>(bits) + 63) / 64),
                   .n = bits};
        return ast_qualified_type(type_intern(c, &t), 0);
    }
    uint32_t size = 0;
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
    AstTypeKind kind{};
    if (size == 1) {
        kind = AstTypeKind::SignedChar;
    } else if (size == 2) {
        kind = AstTypeKind::Short;
    } else if (size == 4) {
        kind = AstTypeKind::Int;
    } else if (size == 8) {
        kind = AstTypeKind::LongLong;
    } else {
        kind = AstTypeKind::Int128;
    }
    /* (WebAssembly, as clang: a wide one is aligned as long long) */
    Ctype t = {.kind = unsign ? type_kind_unsigned(kind) : kind,
               .align = size > 8 && (target_is_x86_64(c) ||
                                     pp::target_is_wasm(c->o->target))
                            ? 8
                            : size,
               .size = size,
               .n = bits};

    return ast_qualified_type(type_intern(c, &t), 0);
}

unsigned type_integer_bits(Context *c, AstQualifiedType t)
{
    if (type_kind(c, t) == AstTypeKind::Enum)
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

        if (p->kind == AstTypeKind::Pointer && !p->flags && !p->ext &&
            p->base == base &&
            p->align == pointer_size(c)) /* (ext: a C++ reference) */
            return ast_qualified_type(i, 0);
    }
    {
        Ctype t = {.kind = AstTypeKind::Pointer,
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
    Ctype t = {.kind = AstTypeKind::Array,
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
    Ctype t = {.kind = AstTypeKind::Array,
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
    if (x->kind == AstTypeKind::Array) {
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
        Ctype *t = &c->types.ty[type_new(c, AstTypeKind::Function)];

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
 * x86-64 calling convention conv (Default: the target's own); 0 if t has no function type
 */
AstQualifiedType function_abi_type(Context *c, AstQualifiedType t,
                                   FunctionAbi conv)
{
    const Ctype *x = type_at(c, t);

    if (x->kind == AstTypeKind::Function)
        return ast_qualified_type(
            ast_type_index(
                type_function(c, x->base, &c->types.params[x->aux], x->n,
                              (x->flags & 0xff) | static_cast<int>(conv) << 8)),
            ast_type_qualifiers(t));
    if (x->kind == AstTypeKind::Pointer && !(x->flags & AstTypeFlagBlock)) {
        AstQualifiedType b = function_abi_type(c, x->base, conv);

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
    const Ctype t = {.kind = AstTypeKind::SveBuiltin,
                     .align = 8,
                     .size = 8,
                     .aux = port::intern_cstr("__externref_t")};
    return ast_qualified_type(type_intern(c, &t), 0);
}

bool type_is_externref(Context *c, AstQualifiedType t)
{
    return pp::target_is_wasm(c->o->target) &&
           type_kind(c, t) == AstTypeKind::SveBuiltin;
}

/* GNU vector of total size bytes with elements elem */
AstQualifiedType type_vector(Context *c, AstQualifiedType elem, uint32_t size)
{
    const Ctype *e = type_at(c, elem);
    Ctype t = {.kind = AstTypeKind::Vector,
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
    if (v.kind == AstTypeKind::SveBuiltin) {
        report_error(c, loc, "_Atomic cannot be applied to sizeless type '%s'",
                     tyname(c, t));
        return t;
    }
    if (v.kind == AstTypeKind::Array || v.kind == AstTypeKind::Function) {
        report_error(c, loc, "_Atomic cannot be applied to %s type '%s' ",
                     v.kind == AstTypeKind::Array ? "array" : "function",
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
    if (v.kind == AstTypeKind::Vector) {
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
    case AstTypeKind::Void:
        return false;
    case AstTypeKind::Array:
        return !(x->flags & AstTypeFlagIncomplete);
    case AstTypeKind::Struct:
    case AstTypeKind::Union:
    case AstTypeKind::Enum:
        return c->types.tags[x->aux].flags & AstRecordFlagComplete;
    default:
        return true;
    }
}

/* integer conversion rank */
int type_rank(Context *c, AstQualifiedType t)
{
    switch (type_kind(c, t)) {
    case AstTypeKind::Bool:
        return 1;
    case AstTypeKind::Char:
    case AstTypeKind::SignedChar:
    case AstTypeKind::UnsignedChar:
        return 2;
    case AstTypeKind::Short:
    case AstTypeKind::UnsignedShort:
        return 3;
    case AstTypeKind::Int:
    case AstTypeKind::UnsignedInt:
        return 4;
    case AstTypeKind::Long:
    case AstTypeKind::UnsignedLong:
        return 5;
    case AstTypeKind::LongLong:
    case AstTypeKind::UnsignedLongLong:
        return 6;
    case AstTypeKind::Int128:
    case AstTypeKind::Uint128:
        return 7;
    case AstTypeKind::Bitint:
    case AstTypeKind::UnsignedBitint:
        return 8;
    case AstTypeKind::Enum:
        return type_rank(c, type_at(c, t)->base);
    default:
        return 0;
    }
}

AstQualifiedType type_basic(AstTypeKind k)
{
    return ast_qualified_type(k, 0);
}

AstQualifiedType type_unsigned(Context *c, AstQualifiedType t)
{
    if (type_kind_is_integer(type_kind(c, t)) && type_at(c, t)->n &&
        !(type_at(c, t)->flags & AstTypeFlagAtomic))
        return type_bitint(c, type_at(c, t)->n, true);
    switch (type_kind(c, t)) {
    case AstTypeKind::Char:
    case AstTypeKind::SignedChar:
        return type_basic(AstTypeKind::UnsignedChar);
    case AstTypeKind::Short:
        return type_basic(AstTypeKind::UnsignedShort);
    case AstTypeKind::Int:
        return type_basic(AstTypeKind::UnsignedInt);
    case AstTypeKind::Long:
        return type_basic(AstTypeKind::UnsignedLong);
    case AstTypeKind::LongLong:
        return type_basic(AstTypeKind::UnsignedLongLong);
    case AstTypeKind::Int128:
        return type_basic(AstTypeKind::Uint128);
    case AstTypeKind::Enum:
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
    AstTypeKind k = es == 1   ? AstTypeKind::Char
                    : es == 2 ? AstTypeKind::Short
                    : es == 4 ? AstTypeKind::Int
                    : es == 8 ? integer_64_kind(c, false)
                              : AstTypeKind::Int128;

    return type_vector(c, type_basic(k),
                       static_cast<uint32_t>(type_at(c, v)->size));
}

/* integer promotion (bit-fields are handled by the caller) */
AstQualifiedType type_promote(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);

    if (k == AstTypeKind::Enum)
        return type_promote(c, type_at(c, t)->base);
    if (type_kind_is_integer(k) && !type_at(c, t)->n && type_rank(c, t) < 4)
        return type_basic(AstTypeKind::Int);
    return ast_qualified_type(type_at(c, t)->canon, 0);
}

AstQualifiedType type_arithmetic_conversion(Context *c, AstQualifiedType a,
                                            AstQualifiedType b)
{

    if (type_is_float(c, a) || type_is_float(c, b)) {
        const AstTypeKind ka = type_is_float(c, a) ? type_kind(c, a)
                                                   : AstTypeKind::Void,
                          kb = type_is_float(c, b) ? type_kind(c, b)
                                                   : AstTypeKind::Void;
        return type_basic(std::max(ka, kb));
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
        return type_unsigned(c, sa ? a : b);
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
    if (x->kind == AstTypeKind::Union && y->kind == AstTypeKind::Union)
        return false;
    if (y->kind == AstTypeKind::Union) {
        x = y;
        b = a;
    }
    if (x->kind != AstTypeKind::Union || !(x->flags & AstTypeFlagTransparent))
        return false;
    const Tag *r = &c->types.tags[x->aux];
    for (const auto &entry : r->fields_range())
        if (type_is_compatible(c, entry.ty, b))
            return true;
    return false;
}

bool type_is_compatible(Context *c, AstQualifiedType a, AstQualifiedType b)
{
    const Ctype *x = {}, *y = {};

    a = canon(c, a), b = canon(c, b);
    if (ast_type_index(a) == ast_type_index(b))
        return true;
    x = type_at(c, a), y = type_at(c, b);
    if ((x->flags ^ y->flags) & AstTypeFlagAtomic)
        return false;
    if (x->flags & AstTypeFlagAtomic)
        return type_is_compatible(c, type_unatomic(c, a), type_unatomic(c, b));
    /* an enum is compatible with its underlying type */
    if (x->kind == AstTypeKind::Enum && y->kind != AstTypeKind::Enum)
        return type_is_compatible(c, x->base, b);
    if (y->kind == AstTypeKind::Enum && x->kind != AstTypeKind::Enum)
        return type_is_compatible(c, a, y->base);
    if (x->kind != y->kind)
        return false;
    if (type_kind_is_integer(x->kind) && x->n != y->n)
        return false;
    switch (x->kind) {
    case AstTypeKind::Pointer:
        return (x->flags & AstTypeFlagBlock) == (y->flags & AstTypeFlagBlock) &&
               type_is_compatible_qualified(c, x->base, y->base);
    case AstTypeKind::Array:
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
                    xv.kind != ValueKind::Integer || !xv.ice)
                    return true;
                xn = static_cast<uint64_t>(xv.i);
            }
            if (y->flags & AstTypeFlagVla) {
                if (!y->n || !constant_eval(c, y->n, &yv) ||
                    yv.kind != ValueKind::Integer || !yv.ice)
                    return true;
                yn = static_cast<uint64_t>(yv.i);
            }
            return xn == yn;
        }
        return x->n == y->n && x->aux == y->aux;
    case AstTypeKind::Function:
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

    if (x->kind == AstTypeKind::Array && y->kind == AstTypeKind::Array) {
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
    if (x->kind == AstTypeKind::Function && y->kind == AstTypeKind::Function) {
        if (x->flags & AstTypeFlagNoPrototype)
            return b;
        return a;
    }
    if (x->kind == AstTypeKind::Pointer && y->kind == AstTypeKind::Pointer)
        return ast_qualified_type(ast_type_index(type_pointer(
                                      c, type_composite(c, x->base, y->base))),
                                  ast_type_qualifiers(a));
    return a;
}

} // namespace cc

} // extern "C++"
