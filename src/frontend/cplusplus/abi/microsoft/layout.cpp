/*
 * Initial Microsoft x64 layout for ordinary classes and unions.
 *
 * [msvc.layout.scalar] [msvc.layout.aggregate] [msvc.layout.union]
 * Microsoft x64 ABI conventions:
 * https://learn.microsoft.com/en-us/cpp/build/x64-software-conventions
 *
 * This independent calculation does not change semantic analysis's Itanium
 * layout. It returns false for features whose Microsoft rules are not yet
 * implemented; callers must never use the Itanium layout as a fallback.
 */
#include <algorithm>
#include <bit>
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{
namespace
{
struct SizeAlign {
    uint64_t size = 0;
    uint32_t alignment = 1;
    bool zero_sized = false;
};

/* The documented scalar sizes apply to Microsoft x64, regardless of the
   host's data model. Types without an established MSVC representation are
   deliberately refused. */
static bool scalar_layout(FundamentalType type, SizeAlign &out)
{
    switch (type) {
    case FundamentalType::Bool:
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        out = {.size = 1, .alignment = 1};
        return true;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Char16T:
    case FundamentalType::WcharT:
        out = {.size = 2, .alignment = 2};
        return true;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::Char32T:
    case FundamentalType::Float:
        out = {.size = 4, .alignment = 4};
        return true;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
    case FundamentalType::Double:
    case FundamentalType::LongDouble:
    case FundamentalType::StdNullptrT:
    case FundamentalType::BuiltinVaList:
        out = {.size = 8, .alignment = 8};
        return true;
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
    case FundamentalType::Float128:
        out = {.size = 16, .alignment = 16};
        return true;
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16:
        out = {.size = 2, .alignment = 2};
        return true;
    default:
        return false;
    }
}

static bool class_layout(const SemanticAnalysis &analysis, EntityIndex index,
                         MicrosoftLayout &out, unsigned depth);

/* the most direct bases any class of c's hierarchy has; false when one
   has a virtual base ([msvc.layout.memptr]: the representation then has
   a vbtable offset, not modelled) */
static bool inheritance_bases(const SemanticAnalysis &analysis, EntityIndex c,
                              int &most, unsigned depth)
{
    if (depth >= 256 || analysis.entity_table[c].details().virtual_base_count)
        return false;
    int direct = 0;
    bool ok = true;
    for (EntityIndex b : analysis.bases_of(analysis.class_of(c))) {
        direct++;
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (!of || !inheritance_bases(analysis, of, most, depth + 1))
            ok = false;
    }
    most = std::max(most, direct);
    return ok;
}

/* a class (not an enum, which has no members either) without data */
static bool empty_record(const SemanticAnalysis &analysis, EntityIndex e)
{
    return analysis.entity_table[e].kind == Entity::Kind::ClassType &&
           analysis.empty_class(analysis.class_of(e));
}

/* whether class c has an empty class anywhere among its bases */
static bool has_empty_base(const SemanticAnalysis &analysis, EntityIndex c,
                           unsigned depth)
{
    bool found = false;
    for (EntityIndex b : analysis.bases_of(analysis.class_of(c))) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (!of || depth >= 256)
            return true;
        if (empty_record(analysis, of) ||
            has_empty_base(analysis, of, depth + 1))
            found = true;
    }
    return found;
}

static bool has_empty_subobject(const SemanticAnalysis &analysis, EntityIndex c,
                                unsigned depth);

/* whether a member of type `type` is an empty class or holds an empty
   subobject; an array is its element type, as clang's */
static bool type_has_empty_subobject(const SemanticAnalysis &analysis,
                                     QualifiedType type, unsigned depth)
{
    const Type *t = &analysis.type_table[type.unqualified()];
    while (t->kind == Type::Kind::Array)
        t = &analysis.type_table[t->operand.unqualified()];
    return t->kind == Type::Kind::ClassType && t->entity &&
           (empty_record(analysis, t->entity) ||
            has_empty_subobject(analysis, t->entity, depth + 1));
}

/* whether a class has an empty subobject (a base or a member) beside its
   bytes: clang moves empty subobjects of one type that would share an
   offset, which the general path does not model */
static bool has_empty_subobject(const SemanticAnalysis &analysis, EntityIndex c,
                                unsigned depth)
{
    if (depth >= 256)
        return true;
    const Entity &x = analysis.entity_table[c];
    for (EntityIndex id : analysis.bases_of(x)) {
        const Type &t =
            analysis.type_table[analysis.entity_table[id].type.unqualified()];
        if (!t.entity || empty_record(analysis, t.entity) ||
            has_empty_subobject(analysis, t.entity, depth + 1))
            return true;
    }
    bool found = false;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        found =
            found || (!member.base_subobject &&
                      type_has_empty_subobject(analysis, member.type, depth));
    }
    return found;
}

/* [msvc.layout.base] the bytes an empty class takes as a base (its non-virtual size): its bases in
   order, a byte more between one that ends with a zero-sized object and one that leads with one, as
   for any class (clang's layoutNonVirtualBase); 0 for a chain of single bases, 1 for
   struct a_m : a_s, m_tag with a_s : s_tag, m_tag : s_tag (m_tag at 1) */
static uint64_t empty_extent(const SemanticAnalysis &analysis, EntityIndex c,
                             unsigned depth)
{
    if (depth >= 256)
        return 0;
    uint64_t size = 0;
    bool have_previous = false;
    for (EntityIndex b : analysis.bases_of(analysis.entity_table[c])) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (!of)
            return size;
        if (have_previous)
            size++;
        size += empty_extent(analysis, of, depth + 1);
        have_previous = true;
    }
    return size;
}

/* [msvc.layout.base] whether an empty class (or a base of it) has an alignment attribute or a member
   of its own (an empty one, [[no_unique_address]]): the extent it takes as a base is then more than
   its bases' (cl.exe: struct alignas(16) E {}; struct A : F, E {}; struct D : A { int x; } has x at
   16), which empty_extent does not model, so the layout is refused */
static bool empty_extent_unmodelled(const SemanticAnalysis &analysis,
                                    EntityIndex c, unsigned depth)
{
    if (depth >= 256)
        return true;
    const Entity &e = analysis.entity_table[c];
    if (e.details().requested_alignment)
        return true;
    for (EntityIndex m : analysis.members_of(e)) {
        if (!analysis.entity_table[m].base_subobject)
            return true;
    }
    bool unmodelled = false;
    for (EntityIndex b : analysis.bases_of(e)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        unmodelled = unmodelled || !of ||
                     empty_extent_unmodelled(analysis, of, depth + 1);
    }
    return unmodelled;
}

static bool type_layout(const SemanticAnalysis &analysis, QualifiedType type,
                        SizeAlign &out, unsigned depth)
{
    if (depth >= 256)
        return false;
    const Type &t = analysis.type_table[type.unqualified()];
    switch (t.kind) {
    case Type::Kind::Fundamental:
        return scalar_layout(t.fundamental, out);
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        out = {.size = 8, .alignment = 8};
        return true;
    case Type::Kind::Matrix:
        return false;
    case Type::Kind::Complex: {
        /* [ext:gnu_complex] two of its element, aligned as one (clang's) */
        if (!type_layout(analysis, t.operand, out, depth + 1))
            return false;
        out.size *= 2;
        return true;
    }
    case Type::Kind::Vector:
    case Type::Kind::ExtVector: {
        /* [msvc.layout.vector] aligned as wide as it is, to 64 bytes */
        uint64_t size = analysis.size_of_type(type);
        if (!size || (size & (size - 1)))
            return false;
        out = {.size = size, .alignment = static_cast<uint32_t>(size)};
        if (size > 64)
            out.alignment = 64;
        return true;
    }
    case Type::Kind::Atomic: {
        /* [ext:clang_atomic] _Atomic(T): a T of up to 16 bytes widened to a
           power of two and aligned to it; a larger one as it is (clang's) */
        SizeAlign inner;
        if (!type_layout(analysis, t.operand, inner, depth + 1) || !inner.size)
            return false;
        out = inner;
        if (inner.size <= 16) {
            uint64_t widened = std::bit_ceil(inner.size);
            out = {.size = widened,
                   .alignment = static_cast<uint32_t>(widened)};
        }
        return true;
    }
    case Type::Kind::Enumeration: {
        /* [msvc.layout.scalar] its underlying type's size and alignment */
        uint64_t size = analysis.size_of_type(type);
        if (!size || size > 8)
            return false;
        out = {.size = size, .alignment = static_cast<uint32_t>(size)};
        return true;
    }
    case Type::Kind::Array: {
        if (!type_layout(analysis, t.operand, out, depth + 1))
            return false;
        /* [dcl.array] a flexible array member (unknown bound) or one of
           bound 0 ([ext:gnu_zero_length_array]) takes no bytes */
        if (!t.bound_known || !t.bound) {
            out.size = 0;
            return true;
        }
        if (t.bound > UINT64_MAX / out.size)
            return false;
        out.size *= t.bound;
        return true;
    }
    case Type::Kind::PointerToMember: {
        /* [msvc.layout.memptr] by the class's inheritance model: single or
           multiple (no virtual base): a data member pointer is a 4-byte
           offset, a function's a pointer, with an adjustment under
           multiple inheritance */
        if (!t.entity)
            return false;
        int bases = 0;
        if (!inheritance_bases(analysis, t.entity, bases, depth + 1))
            return false;
        bool function = analysis.type_table[t.operand.unqualified()].kind ==
                        Type::Kind::Function;
        if (!function) {
            out = {.size = 4, .alignment = 4};
            return true;
        }
        out = {.size = 8, .alignment = 8};
        if (bases > 1)
            out = {.size = 16, .alignment = 8};
        return true;
    }
    case Type::Kind::ClassType: {
        MicrosoftLayout nested;
        if (!t.entity || !class_layout(analysis, t.entity, nested, depth + 1))
            return false;
        out = {.size = nested.size,
               .alignment = nested.alignment,
               .zero_sized = nested.zero_sized};
        return true;
    }
    default:
        return false;
    }
}

static bool align_checked(uint64_t n, uint32_t alignment, uint64_t &result)
{
    uint64_t padding = (alignment - n % alignment) % alignment;
    if (n > UINT64_MAX - padding)
        return false;
    result = n + padding;
    return true;
}

static bool class_layout_first(const SemanticAnalysis &analysis,
                               EntityIndex index, MicrosoftLayout &out,
                               unsigned depth)
{
    if (depth >= 256)
        return false;
    const Entity &x = analysis.entity_table[index];
    if (x.kind != Entity::Kind::ClassType || !x.defined ||
        x.member_ill_formed || x.details().virtual_base_count)
        return false;
    uint64_t size = 0;
    uint32_t alignment = 1;
    /* an empty member beside an empty base: MSVC's placement is refused */
    bool has_empty_member = false;
    uint32_t listed_bases = 0;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        const Type &t = analysis.type_table[member.type.unqualified()];
        if (member.base_subobject) {
            /* [msvc.layout.base] clang puts more bytes around a base that
               is empty by several bases, or that leads with an empty base
               after another, than modelled here: refused until written */
            bool several_bases =
                t.entity &&
                analysis.entity_table[t.entity].details().base_count > 1;
            bool leads_empty =
                t.entity && has_empty_base(analysis, t.entity, 0);
            if ((several_bases && t.entity &&
                 empty_record(analysis, t.entity)) ||
                (several_bases && leads_empty) || (listed_bases && leads_empty))
                return false;
            listed_bases++;
        }
        if (!member.base_subobject && t.kind == Type::Kind::ClassType &&
            t.entity && empty_record(analysis, t.entity))
            has_empty_member = true;
    }
    /* [msvc.layout.base] an empty base of several empty bases takes bytes
       (clang puts the second at offset 1), which is not modelled */
    for (EntityIndex b : analysis.bases_of(x)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (of && analysis.entity_table[of].details().base_count > 1 &&
            empty_record(analysis, of))
            return false;
    }
    /* [msvc.layout.base] the members list holds the bases that are not
       empty; an empty base takes no room only when it is the single base
       and no member is empty too, other cases are refused until checked
       against MSVC. */
    /* ... or when every base is empty, of its own type, and the class has
       no member: they all take offset 0 and the class its minimum size */
    bool only_empty_bases = !x.details().dynamic && !has_empty_member &&
                            !listed_bases && !x.member_count;
    if (only_empty_bases) {
        uint32_t seen = 0;
        for (EntityIndex b : analysis.bases_of(x)) {
            TypeIndex base_type = analysis.entity_table[b].type.unqualified();
            for (EntityIndex c : analysis.bases_of(x)) {
                if (c == b)
                    break;
                if (analysis.entity_table[c].type.unqualified() == base_type)
                    return false;
            }
            SizeAlign base;
            if (!type_layout(analysis, analysis.entity_table[b].type, base,
                             depth + 1))
                return false;
            if (base.zero_sized)
                return false;
            alignment = std::max(alignment, base.alignment);
            seen++;
        }
        only_empty_bases = seen == x.details().base_count;
    }
    /* ... or empty leaf classes among other bases that have none, the
       shape of a lambda overload set (the repeated types are refused
       above): the empty ones take no bytes */
    bool empty_with_one = false;
    if (listed_bases && !has_empty_member && !x.details().dynamic) {
        empty_with_one = true;
        for (EntityIndex b : analysis.bases_of(x)) {
            EntityIndex of =
                analysis.type_table[analysis.entity_table[b].type.unqualified()]
                    .entity;
            if (!of || analysis.entity_table[of].details().base_count)
                empty_with_one = false;
        }
    }
    if (listed_bases != x.details().base_count && !only_empty_bases &&
        !empty_with_one && (x.details().base_count != 1 || x.details().dynamic))
        return false;
    /* (an empty base left out of the members list that carries an alignment attribute raises the
       class's alignment: the general path's; a class of empty bases only collects them above) */
    if (listed_bases != x.details().base_count && !only_empty_bases) {
        for (EntityIndex b : analysis.bases_of(x)) {
            EntityIndex of =
                analysis.type_table[analysis.entity_table[b].type.unqualified()]
                    .entity;
            if (of && empty_extent_unmodelled(analysis, of, 0))
                return false;
        }
    }
    /* [msvc.layout.vfptr] a dynamic class has a vfptr at offset 0: its
       first base's when that one is dynamic, else its own before the bases
       and members */
    bool dynamic_first_base = false;
    bool dynamic_base = false;
    bool first = true;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        if (member.base_subobject) {
            const Type &t = analysis.type_table[member.type.unqualified()];
            bool dynamic =
                t.entity && analysis.entity_table[t.entity].details().dynamic;
            if (dynamic)
                dynamic_base = true;
            if (dynamic && first)
                dynamic_first_base = true;
        }
        first = false;
    }
    /* [msvc.layout.base] cl.exe lays the bases with a vfptr out first, in declaration order, then the
       others, then the members (struct D : NP, P { int x; } is P at 0, NP at 16, x at 20): measured on
       cl.exe 19.52; with empty bases in a run of two or more the run's bytes follow the declaration
       order, which is not modelled together with this */
    bool dynamic_bases_first =
        x.details().dynamic && dynamic_base && !dynamic_first_base;
    /* (a second base with a vfptr is placed by the general path's rules) */
    uint32_t dynamic_bases = 0;
    for (EntityIndex b : analysis.bases_of(x)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (of && analysis.entity_table[of].details().dynamic)
            dynamic_bases++;
    }
    if (dynamic_bases > 1)
        return false;
    if (x.details().dynamic && !dynamic_base) {
        size = 8;
        alignment = 8;
        /* [msvc.layout.pack] #pragma pack(N) caps the vfptr's alignment too */
        if (x.details().max_field_alignment)
            alignment =
                std::min<uint32_t>(alignment, x.details().max_field_alignment);
    }
    /* [msvc.layout.bitfield] bit-fields share a storage unit of their
       type's size while the width fits and the type's size is the same as
       the previous bit-field's; clang's MicrosoftRecordLayoutBuilder */
    bool last_nonzero_bit_field = false, first_member = true;
    uint64_t bit_field_unit = 0, remaining_bits = 0;
    /* [msvc.layout.base] the empty bases of a run (several in a row) each
       take a byte but the last one, which the next base or member shares:
       the run before each listed base, and the one before the members */
    OwnedArray<uint32_t> runs;
    uint32_t run = 0, next_run = 0;
    for (EntityIndex b : analysis.bases_of(x)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (of && empty_record(analysis, of)) {
            run++;
        } else {
            runs.append(run);
            run = 0;
        }
    }
    bool trailing_applied = false;
    OwnedArray<EntityIndex> placement;
    if (dynamic_bases_first) {
        for (uint32_t r : runs)
            if (r > 1)
                return false;
        if (run > 1)
            return false;
        for (int pass = 0; pass < 2; pass++)
            for (EntityIndex id : analysis.members_of(x)) {
                const Entity &member = analysis.entity_table[id];
                const Type &t = analysis.type_table[member.type.unqualified()];
                bool dynamic_member =
                    member.base_subobject && t.entity &&
                    analysis.entity_table[t.entity].details().dynamic;
                if (pass == 0 && dynamic_member)
                    placement.append(id);
                if (pass == 1 && !dynamic_member)
                    placement.append(id);
            }
    } else {
        for (EntityIndex id : analysis.members_of(x))
            placement.append(id);
    }
    for (EntityIndex id : placement) {
        const Entity &member = analysis.entity_table[id];
        if (member.base_subobject && next_run < runs.size() &&
            runs[next_run++] > 1)
            size += runs[next_run - 1] - 1;
        if (!member.base_subobject && !trailing_applied) {
            trailing_applied = true;
            if (run > 1)
                size += run - 1;
        }
        /* (clang's no_unique_address: clang's MS ABI ignores
           [[no_unique_address]]: the member is laid out as any other) */
        if (member.details().max_field_alignment)
            return false;
        SizeAlign field;
        if (!type_layout(analysis, member.type, field, depth + 1))
            return false;
        /* [msvc.layout.base] a base subobject of a zero-sized class takes
           no bytes (clang's non-virtual size) */
        if (member.base_subobject && field.zero_sized) {
            /* (after other bases clang places it differently: refused) */
            bool empty_base_too = false;
            for (uint32_t r : runs)
                if (r)
                    empty_base_too = true;
            if (size || !first_member || empty_base_too)
                return false;
            field.size = 0;
        }
        first_member = false;
        /* [msvc.layout.pack] #pragma pack(N): the member's alignment is at
           most N; __declspec(align(N)) on the member raises it after */
        uint32_t pack = x.details().max_field_alignment;
        /* [ext:gnu_attributes] packed on the class: pack(1) */
        if (x.gnu_flags.has(GnuFlag::Packed) || member.packed ||
            member.gnu_flags.has(GnuFlag::Packed))
            pack = 1;
        if (pack)
            field.alignment = std::min<uint32_t>(field.alignment, pack);
        /* [msvc.layout.align] __declspec(align(N)) on a member raises its
           alignment (never lowers it) */
        field.alignment =
            std::max(field.alignment, member.details().requested_alignment);
        /* [dcl.align] an alignment-specifier (alignas) of the member is its
           entity's alignment */
        field.alignment = std::max(field.alignment, member.details().alignment);
        uint64_t offset = 0;
        if (member.bit_field) {
            uint64_t width = member.details().bit_width;
            width = std::min<uint64_t>(width, field.size * 8);
            if (!width) {
                /* a zero width: ignored unless it follows a bit-field,
                   then the next member starts a new unit */
                out.members.append({.entity = id, .bit_field = true});
                if (!last_nonzero_bit_field)
                    continue;
                last_nonzero_bit_field = false;
                if (x.union_) {
                    size = std::max(size, field.size);
                    continue;
                }
                alignment = std::max(alignment, field.alignment);
                if (!align_checked(size, field.alignment, offset))
                    return false;
                size = offset;
                continue;
            }
            if (!x.union_ && last_nonzero_bit_field &&
                bit_field_unit == field.size && width <= remaining_bits) {
                uint64_t at = size * 8 - remaining_bits;
                remaining_bits -= width;
                out.members.append({.entity = id,
                                    .offset = at / 8,
                                    .bit_offset = at,
                                    .bit_field = true});
                continue;
            }
            last_nonzero_bit_field = true;
            bit_field_unit = field.size;
            if (x.union_) {
                size = std::max(size, field.size);
                out.members.append({.entity = id, .bit_field = true});
                continue;
            }
            if (!align_checked(size, field.alignment, offset) ||
                offset > UINT64_MAX - field.size)
                return false;
            size = offset + field.size;
            alignment = std::max(alignment, field.alignment);
            remaining_bits = field.size * 8 - width;
            out.members.append({.entity = id,
                                .offset = offset,
                                .bit_offset = offset * 8,
                                .bit_field = true});
            continue;
        }
        last_nonzero_bit_field = false;
        if (!x.union_ && !align_checked(size, field.alignment, offset))
            return false;
        if (offset > UINT64_MAX - field.size)
            return false;
        uint64_t end = offset + field.size;
        size = std::max(size, end);
        alignment = std::max(alignment, field.alignment);
        out.members.append({.entity = id, .offset = offset});
    }
    if (!trailing_applied && run > 1)
        size += run - 1;
    /* [msvc.layout.align] __declspec(align(N)) on the class: the larger */
    alignment = std::max(alignment, x.details().requested_alignment);
    /* [msvc.layout.empty] a class with no bytes is as big as it is
       aligned (1 when it has no alignment of its own) */
    out.zero_sized = !size && !empty_record(analysis, index);
    if (!size)
        size = alignment;
    if (!align_checked(size, alignment, out.size))
        return false;
    out.alignment = alignment;
    return true;
}

/* the direct bases in layout order: those with a vfptr first, in
   declaration order (the first is clang's primary base), then the others */
static void bases_in_layout_order(const SemanticAnalysis &analysis,
                                  const Entity &x,
                                  OwnedArray<EntityIndex> &order)
{
    for (int pass = 0; pass < 2; pass++)
        for (EntityIndex id : analysis.bases_of(x)) {
            EntityIndex of =
                analysis
                    .type_table[analysis.entity_table[id].type.unqualified()]
                    .entity;
            bool dynamic = of && analysis.entity_table[of].details().dynamic;
            if (dynamic == (pass == 0))
                order.append(id);
        }
}

/* whether a class holds no byte before the one a complete object is given:
   empty, or of zero-length arrays and such classes alone */
static bool holds_no_bytes(const SemanticAnalysis &analysis, EntityIndex c,
                           unsigned depth)
{
    if (empty_record(analysis, c))
        return true;
    const Entity &x = analysis.entity_table[c];
    if (depth >= 256 || x.details().dynamic)
        return false;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        if (member.bit_field)
            return false;
        QualifiedType t = member.type;
        bool no_elements = false;
        while (analysis.type_table[t.unqualified()].kind == Type::Kind::Array) {
            SizeAlign whole;
            if (type_layout(analysis, t, whole, depth + 1) && !whole.size)
                no_elements = true;
            t = analysis.type_table[t.unqualified()].operand;
        }
        if (no_elements && !member.base_subobject)
            continue;
        EntityIndex of = analysis.type_table[t.unqualified()].entity;
        if (!of ||
            analysis.type_table[t.unqualified()].kind !=
                Type::Kind::ClassType ||
            !holds_no_bytes(analysis, of, depth + 1))
            return false;
    }
    return true;
}

/* [msvc.layout.base] clang's EndsWithZeroSizedObject: true for an empty
   class; else the last base's, overwritten by each member of class type (or
   array of one); members of other types leave it */
static bool ends_with_zero_sized(const SemanticAnalysis &analysis,
                                 EntityIndex c, unsigned depth)
{
    if (holds_no_bytes(analysis, c, depth))
        return true;
    if (depth >= 256)
        return false;
    const Entity &x = analysis.entity_table[c];
    bool ends = false;
    OwnedArray<EntityIndex> order;
    bases_in_layout_order(analysis, x, order);
    if (!order.empty()) {
        EntityIndex last =
            analysis
                .type_table[analysis.entity_table[order[order.size() - 1]]
                                .type.unqualified()]
                .entity;
        ends = last && ends_with_zero_sized(analysis, last, depth + 1);
    }
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        if (member.base_subobject)
            continue;
        QualifiedType t = member.type;
        while (analysis.type_table[t.unqualified()].kind == Type::Kind::Array)
            t = analysis.type_table[t.unqualified()].operand;
        EntityIndex of = analysis.type_table[t.unqualified()].entity;
        if (of &&
            analysis.type_table[t.unqualified()].kind == Type::Kind::ClassType)
            ends = ends_with_zero_sized(analysis, of, depth + 1);
    }
    return ends;
}

/* [msvc.layout.base] clang's LeadsWithZeroSizedBase: an empty class, or one
   whose first base (at offset 0) leads so; members do not count */
static bool leads_with_zero_sized(const SemanticAnalysis &analysis,
                                  EntityIndex c, unsigned depth)
{
    const Entity &x = analysis.entity_table[c];
    if (empty_record(analysis, c))
        return true;
    if (depth >= 256)
        return false;
    OwnedArray<EntityIndex> order;
    bases_in_layout_order(analysis, x, order);
    if (!order.empty()) {
        EntityIndex of =
            analysis
                .type_table[analysis.entity_table[order[0]].type.unqualified()]
                .entity;
        return of && leads_with_zero_sized(analysis, of, depth + 1);
    }
    return false;
}

/* [msvc.layout.base] clang's MicrosoftRecordLayoutBuilder for a class
   without virtual bases, bit-fields, packing or alignment attributes: the
   vfptr, then each base (a byte more when a base that ends with a
   zero-sized object is followed by one that leads with one), then the
   members.  The cases class_layout_first knows are its; this one takes
   what that one refuses. */
static bool class_layout_general(const SemanticAnalysis &analysis,
                                 EntityIndex index, MicrosoftLayout &out,
                                 unsigned depth)
{
    if (depth >= 256)
        return false;
    const Entity &x = analysis.entity_table[index];
    if (x.kind != Entity::Kind::ClassType || !x.defined ||
        x.member_ill_formed || x.union_ || x.details().virtual_base_count ||
        x.gnu_flags.has(GnuFlag::Packed))
        return false;
    /* [msvc.layout.pack] #pragma pack(N) caps each base's and member's
       alignment */
    const uint32_t pack = x.details().max_field_alignment;
    bool own_vfptr = x.details().dynamic;
    for (EntityIndex b : analysis.bases_of(x)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (of && analysis.entity_table[of].details().dynamic)
            own_vfptr = false;
    }
    if (own_vfptr) {
        for (EntityIndex b : analysis.bases_of(x)) {
            EntityIndex of =
                analysis.type_table[analysis.entity_table[b].type.unqualified()]
                    .entity;
            if (of && has_empty_subobject(analysis, of, 0))
                return false;
        }
    }
    uint64_t size = 0;
    uint32_t alignment = 1;
    OwnedArray<EntityIndex> order;
    bases_in_layout_order(analysis, x, order);
    bool dynamic_base = false;
    for (EntityIndex id : order) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[id].type.unqualified()]
                .entity;
        if (of && analysis.entity_table[of].details().dynamic)
            dynamic_base = true;
    }
    if (x.details().dynamic && !dynamic_base) {
        size = 8;
        alignment = 8;
        if (pack)
            alignment = std::min<uint32_t>(alignment, pack);
    }
    EntityIndex previous;
    bool have_previous = false;
    /* (the empty bases are among bases_of only) */
    for (EntityIndex id : order) {
        const Entity &member = analysis.entity_table[id];
        SizeAlign field;
        if (!type_layout(analysis, member.type, field, depth + 1))
            return false;
        EntityIndex of = analysis.type_table[member.type.unqualified()].entity;
        if (!of || field.zero_sized)
            return false;
        if (pack)
            field.alignment = std::min<uint32_t>(field.alignment, pack);
        uint64_t offset = 0;
        if (have_previous && ends_with_zero_sized(analysis, previous, 0) &&
            leads_with_zero_sized(analysis, of, depth + 1)) {
            size++;
        }
        if (!align_checked(size, field.alignment, offset))
            return false;
        size = offset;
        if (empty_record(analysis, of)) {
            /* (with nothing placed after the empty bases the class takes its alignment as its
               size, as libc++'s __max_align_impl has it; else the extent matters) */
            if (!analysis.members_of(x).empty() &&
                empty_extent_unmodelled(analysis, of, 0))
                return false;
            size += empty_extent(analysis, of, 0);
        } else
            size += field.size;
        previous = of;
        have_previous = true;
        alignment = std::max(alignment, field.alignment);
        if (!empty_record(analysis, of))
            out.members.append({.entity = id, .offset = offset});
    }
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        if (member.base_subobject)
            continue;
        if (member.bit_field || member.details().max_field_alignment ||
            member.gnu_flags.has(GnuFlag::Packed))
            return false;
        SizeAlign field;
        if (!type_layout(analysis, member.type, field, depth + 1))
            return false;
        /* (an alignment attribute that raises it: the first path's) */
        if (member.details().requested_alignment > field.alignment ||
            member.details().alignment > field.alignment)
            return false;
        if (pack)
            field.alignment = std::min<uint32_t>(field.alignment, pack);
        /* [msvc.layout.empty] an empty member beside an empty base or another
           empty member is placed as any member (cl.exe: E e after a base E is
           at 0, two empty members at 0 and 1) */
        const Type &mt = analysis.type_table[member.type.unqualified()];
        bool empty_member = mt.entity && empty_record(analysis, mt.entity);
        /* (a zero-length array: its placement is the first path's) */
        if (!field.size && !empty_member)
            return false;
        uint64_t offset = 0;
        if (!align_checked(size, field.alignment, offset))
            return false;
        if (field.size > UINT64_MAX - offset)
            return false;
        size = offset + field.size;
        alignment = std::max(alignment, field.alignment);
        out.members.append({.entity = id, .offset = offset});
    }
    alignment = std::max(alignment, x.details().requested_alignment);
    if (!size)
        size = alignment;
    if (!align_checked(size, alignment, out.size))
        return false;
    out.alignment = alignment;
    return true;
}

/* whether a class has a bit-field or a member an alignment attribute raises:
   the general path leaves those to the first one */
static bool has_bit_field_or_aligned_member(const SemanticAnalysis &analysis,
                                            const Entity &x)
{
    bool found = false;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        found = found ||
                (!member.base_subobject &&
                 (member.bit_field || member.details().requested_alignment ||
                  member.details().alignment));
    }
    return found;
}

static bool class_layout(const SemanticAnalysis &analysis, EntityIndex index,
                         MicrosoftLayout &out, unsigned depth)
{
    /* a class with an empty base (or a base with an empty subobject, or a
       base with a vfptr beside others) takes the general path; every other
       class the first path, as before the general one existed */
    bool empty_base = false;
    uint32_t dynamic_bases = 0;
    for (EntityIndex b : analysis.bases_of(analysis.entity_table[index])) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (!of || empty_record(analysis, of) ||
            has_empty_subobject(analysis, of, 0))
            empty_base = true;
        if (of && analysis.entity_table[of].details().dynamic)
            dynamic_bases++;
    }
    bool general = empty_base || dynamic_bases > 1;
    if (general && class_layout_general(analysis, index, out, depth))
        return true;
    out.members.clear();
    /* (a class the general path leaves to the first one, as before it
       existed: bit-fields and alignment attributes, no vfptr beside other
       bases) */
    bool first = !general || (dynamic_bases <= 1 &&
                              has_bit_field_or_aligned_member(
                                  analysis, analysis.entity_table[index]));
    if (first && class_layout_first(analysis, index, out, depth))
        return true;
    out.members.clear();
    out.size = 0;
    out.alignment = 1;
    return false;
}
} // namespace

bool microsoft_class_layout(const SemanticAnalysis &analysis, EntityIndex index,
                            MicrosoftLayout &out)
{
    out.members.clear();
    out.size = 0;
    out.alignment = 1;
    if (class_layout(analysis, index, out, 0))
        return true;
    out.members.clear();
    out.size = 0;
    out.alignment = 1;
    return false;
}
bool microsoft_member_pointer_layout(const SemanticAnalysis &analysis,
                                     QualifiedType t, uint64_t &size,
                                     uint32_t &alignment)
{
    SizeAlign layout;
    if (!type_layout(analysis, t, layout, 0))
        return false;
    size = layout.size;
    alignment = layout.alignment;
    return true;
}

/* [msvc.layout.aggregate] Publish a layout only after every member has
   succeeded, so an unsupported class cannot retain an Itanium layout. */
const char *microsoft_class_layout_apply(SemanticAnalysis &analysis,
                                         EntityIndex index)
{
    MicrosoftLayout layout;
    Entity &record = analysis.entity_table[index];
    if (!microsoft_class_layout(analysis, index, layout)) {
        analysis.entity_table.set(record, &EntityDetails::size, 0);
        return "impl.msvc.layout";
    }
    for (const MicrosoftLayoutMember &member : layout.members)
        analysis.entity_table.set(analysis.entity_table[member.entity],
                                  &EntityDetails::offset, member.offset);
    for (const MicrosoftLayoutMember &member : layout.members)
        if (member.bit_field)
            analysis.entity_table.set(analysis.entity_table[member.entity],
                                      &EntityDetails::bit_offset,
                                      member.bit_offset);
    analysis.entity_table.set(record, &EntityDetails::size, layout.size);
    analysis.entity_table.set(record, &EntityDetails::data_size, layout.size);
    analysis.entity_table.set(record, &EntityDetails::alignment,
                              layout.alignment);
    analysis.entity_table.set(record, &EntityDetails::nv_size, layout.size);
    analysis.entity_table.set(record, &EntityDetails::nv_alignment,
                              layout.alignment);
    record.no_bytes = false;
    return "";
}
} // namespace cplusplus
