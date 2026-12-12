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
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{
namespace
{
struct SizeAlign {
    uint64_t size = 0;
    uint32_t alignment = 1;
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
        out = {1, 1};
        return true;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Char16T:
    case FundamentalType::WcharT:
        out = {2, 2};
        return true;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::Char32T:
    case FundamentalType::Float:
        out = {4, 4};
        return true;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
    case FundamentalType::Double:
    case FundamentalType::LongDouble:
    case FundamentalType::StdNullptrT:
        out = {8, 8};
        return true;
    default:
        return false;
    }
}

static bool class_layout(const SemanticAnalysis &analysis, EntityIndex index,
                         MicrosoftLayout &out, unsigned depth);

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
        out = {8, 8};
        return true;
    case Type::Kind::Array: {
        if (!t.bound_known || !t.bound ||
            !type_layout(analysis, t.operand, out, depth + 1) ||
            t.bound > UINT64_MAX / out.size)
            return false;
        out.size *= t.bound;
        return true;
    }
    case Type::Kind::ClassType: {
        MicrosoftLayout nested;
        if (!t.entity || !class_layout(analysis, t.entity, nested, depth + 1))
            return false;
        out = {nested.size, nested.alignment};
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
        x.member_ill_formed || x.details().virtual_base_count ||
        x.details().dynamic || x.details().requested_alignment ||
        x.details().max_field_alignment || x.gnu_flags.has(GnuFlag::Packed))
        return false;
    uint64_t size = 0;
    uint32_t alignment = 1;
    /* an empty member beside an empty base: MSVC's placement is refused */
    bool has_empty_member = false;
    uint32_t listed_bases = 0;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        if (member.base_subobject)
            listed_bases++;
        const Type &t = analysis.type_table[member.type.unqualified()];
        if (!member.base_subobject && t.kind == Type::Kind::ClassType &&
            t.entity && analysis.empty_class(t.entity))
            has_empty_member = true;
    }
    /* [msvc.layout.base] the members list holds the bases that are not
       empty; an empty base takes no room only when it is the single base
       and no member is empty too, other cases are refused until checked
       against MSVC. */
    if (listed_bases != x.details().base_count &&
        (x.details().base_count != 1 || has_empty_member))
        return false;
    for (EntityIndex id : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[id];
        if (member.bit_field || member.no_unique_address || member.packed ||
            member.gnu_flags.has(GnuFlag::Packed) ||
            member.details().requested_alignment)
            return false;
        SizeAlign field;
        if (!type_layout(analysis, member.type, field, depth + 1))
            return false;
        uint64_t offset = 0;
        if (!x.union_ && !align_checked(size, field.alignment, offset))
            return false;
        if (offset > UINT64_MAX - field.size)
            return false;
        uint64_t end = offset + field.size;
        if (end > size)
            size = end;
        if (field.alignment > alignment)
            alignment = field.alignment;
        out.members.append({id, offset});
    }
    if (!size)
        size = 1;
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
