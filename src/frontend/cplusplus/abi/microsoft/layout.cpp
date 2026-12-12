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
    if (depth >= 64 || analysis.entity_table[c].details().virtual_base_count)
        return false;
    int direct = 0;
    bool ok = true;
    for (EntityIndex b : analysis.bases_of(c)) {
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

/* whether class c has an empty class anywhere among its bases */
static bool has_empty_base(const SemanticAnalysis &analysis, EntityIndex c,
                           unsigned depth)
{
    bool found = false;
    for (EntityIndex b : analysis.bases_of(c)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (!of || depth >= 64)
            return true;
        if (analysis.empty_class(of) || has_empty_base(analysis, of, depth + 1))
            found = true;
    }
    return found;
}

/* whether one class is a base more than once in c's hierarchy: clang then
   moves empty subobjects that would share an offset, not modelled */
static bool repeated_base(const SemanticAnalysis &analysis, EntityIndex c,
                          OwnedArray<EntityIndex> &seen, unsigned depth)
{
    if (depth >= 64)
        return true;
    bool repeated = false;
    for (EntityIndex b : analysis.bases_of(c)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (!of)
            return true;
        for (EntityIndex earlier : seen)
            if (earlier == of)
                repeated = true;
        seen.append(of);
        if (repeated_base(analysis, of, seen, depth + 1))
            repeated = true;
    }
    return repeated;
}

static bool type_layout(const SemanticAnalysis &analysis, QualifiedType type,
                        SizeAlign &out, unsigned depth)
{
    if (depth >= 64)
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
        /* [ext:clang_atomic] _Atomic(T): T's size, rounded up to a power
           of two up to 8 bytes (clang's), aligned to it */
        SizeAlign inner;
        if (!type_layout(analysis, t.operand, inner, depth + 1) ||
            inner.size > 8 || (inner.size & (inner.size - 1)))
            return false;
        out = {.size = inner.size,
               .alignment = static_cast<uint32_t>(inner.size)};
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

static bool class_layout(const SemanticAnalysis &analysis, EntityIndex index,
                         MicrosoftLayout &out, unsigned depth)
{
    if (depth >= 64)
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
            if ((several_bases && t.entity && analysis.empty_class(t.entity)) ||
                (several_bases && leads_empty) || (listed_bases && leads_empty))
                return false;
            listed_bases++;
        }
        if (!member.base_subobject && t.kind == Type::Kind::ClassType &&
            t.entity && analysis.empty_class(t.entity))
            has_empty_member = true;
    }
    {
        OwnedArray<EntityIndex> seen;
        if (repeated_base(analysis, index, seen, 0))
            return false;
    }
    /* [msvc.layout.base] an empty base of several empty bases takes bytes
       (clang puts the second at offset 1), which is not modelled */
    for (EntityIndex b : analysis.bases_of(x)) {
        EntityIndex of =
            analysis.type_table[analysis.entity_table[b].type.unqualified()]
                .entity;
        if (of && analysis.entity_table[of].details().base_count > 1 &&
            analysis.empty_class(of))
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
        !empty_with_one &&
        (x.details().base_count != 1 || has_empty_member ||
         x.details().dynamic))
        return false;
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
    if (x.details().dynamic && dynamic_base && !dynamic_first_base)
        return false;
    if (x.details().dynamic && !dynamic_base) {
        size = 8;
        alignment = 8;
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
        if (of && analysis.empty_class(of)) {
            run++;
        } else {
            runs.append(run);
            run = 0;
        }
    }
    bool trailing_applied = false;
    for (EntityIndex id : analysis.members_of(x)) {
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
    out.zero_sized = !size && !analysis.empty_class(index);
    if (!size)
        size = alignment;
    if (!align_checked(size, alignment, out.size))
        return false;
    out.alignment = alignment;
    return true;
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
