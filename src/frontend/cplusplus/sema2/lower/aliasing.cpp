/* [basic.lval]/11: "If a program attempts to access the stored value of an
   object through a glvalue whose type is not similar to one of the following
   types the behavior is undefined": the alias tags of loads and stores
   (SPEC-vir.md 7.2), by which a store of one type does not write what a load
   of another reads */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :model;
import :context;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{
namespace
{

using codegen::gen::AliasTag;

/* a union's member, or part of one: "a non-static data member of a union" may
   be read where another was written ([ext:gnu_attributes]: as clang) */
bool is_in_union(Expression e)
{
    while (true) {
        switch (e.kind()) {
        case ExpressionKind::Member:
            if (e.accessed_member().scope().owner()->as_class()->key() ==
                ClassKey::Union)
                return true;
            e = e.object();
            break;
        /* (an element of a member array) */
        case ExpressionKind::Indirection:
        case ExpressionKind::Conversion:
            e = e.operand();
            break;
        case ExpressionKind::Binary:
            if (!e.type().as_pointer())
                return false;
            if (e.left().type().as_pointer())
                e = e.left();
            else
                e = e.right();
            break;
        /* (either operand, or a vector's lane) */
        case ExpressionKind::Conditional:
        case ExpressionKind::VectorElement:
            return true;
        default:
            return false;
        }
    }
}

} // namespace

/* [basic.lval]/11.2: signed and unsigned of a type share its tag; /11.3: char,
   unsigned char and std::byte access any object (and char8_t here).  An
   enumeration has its underlying type's, all pointers and references one. */
AliasTag Lowering::alias_tag(Type type) const
{
    if (context.has_may_alias || !back_end.strict_aliasing() ||
        type.is_volatile() || type.as_atomic())
        return AliasTag::Anything;
    if (type.as_pointer() || type.as_reference())
        return AliasTag::Pointer;
    if (!type.is_integral() && !type.is_enumeration() &&
        !type.is_floating_point())
        return AliasTag::Anything;
    switch (type.representation()) {
    case FundamentalType::Bool:
        return AliasTag::Bool;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
        return AliasTag::Short;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
        return AliasTag::Int;
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
        return AliasTag::Long;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return AliasTag::LongLong;
    case FundamentalType::Float:
        return AliasTag::Float;
    case FundamentalType::Double:
        return AliasTag::Double;
    case FundamentalType::LongDouble:
        return AliasTag::LongDouble;
    default:
        return AliasTag::Anything;
    }
}

AliasTag Lowering::alias_tag(Expression glvalue) const
{
    AliasTag tag = alias_tag(glvalue.type());
    if (tag == AliasTag::Anything || is_in_union(glvalue))
        return AliasTag::Anything;
    return tag;
}

} // namespace cplusplus::sema2

} // extern "C++"
