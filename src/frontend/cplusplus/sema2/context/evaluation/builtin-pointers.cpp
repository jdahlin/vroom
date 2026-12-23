/*
 * builtin-pointers.cpp: [impl.clang] the builtins that ask about an address's
 * alignment (evaluator.h): what the object pointed into is declared to have,
 * and no more.
 */
#include <algorithm>
#include <bit>
#include "evaluator.h"

namespace cplusplus::sema2
{

/* [impl.clang]: the alignment clang takes an address's object to have: the
   declared one, on x86-64 an array of 16 bytes or more a variable of its own
   at least 16; none: not known here */
Optional<uint64_t> Evaluator::base_alignment(ConstantAddress at)
{
    Optional<Variable> variable;
    Optional<Type> type;
    switch (at.base()) {
    case Base::Variable:
        variable = context.declaration(at.declaration()).as_variable();
        break;
    case Base::Object: {
        auto place = memory.find(at.number());
        if (!place)
            return none_value;
        if (auto name = memory.named_by(*place))
            variable = context.declaration(*name).as_variable();
        else
            type = context.bound_type(memory[*place].block.type);
        break;
    }
    case Base::StringLiteral:
        type = context.expression(at.string()).type();
        break;
    case Base::Temporary:
        type = context.bound_type(memory.kept(at.number()).type);
        break;
    case Base::Null:
    case Base::Function:
    case Base::VirtualTable:
    case Base::Label:
    case Base::TypeInfo:
        return none_value;
    }
    if (variable)
        type = variable->type();
    auto layout = context.layout(*type);
    if (!layout)
        return none_value;
    uint64_t alignment = layout->alignment;
    if (variable) {
        SymbolAttributes asked = variable->symbol_attributes();
        /* (a typedef-name's lesser alignment is not what the type says) */
        if (asked.alias_alignment)
            return none_value;
        alignment = std::max<uint64_t>(asked.alignment, alignment);
        if (context.is_x86_64() && type->as_array() && layout->size >= 16 &&
            alignment < 16)
            alignment = 16;
    }
    return alignment;
}

/* [impl.clang]: the alignment a builtin is given, a power of two */
Optional<uint64_t> Evaluator::asked_alignment(Expression argument)
{
    Evaluated given = prvalue(argument);
    if (!given)
        return none_value;
    if (!std::has_single_bit(given.value) || given.value > object_size_limit) {
        (void)stated(argument, "requested alignment is not a power of 2");
        return none_value;
    }
    return given.value;
}

/* [impl.clang]: __builtin_align_up, _down and is_aligned of a pointer: an
   address whose alignment the object's does not tell is no constant */
Evaluated Evaluator::aligned_pointer(Expression call, BuiltinId id)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression pointer = *next;
    Evaluated from = prvalue(pointer);
    if (!from)
        return from;
    Optional<uint64_t> alignment = asked_alignment(*++next);
    if (!alignment)
        return {};
    ConstantAddress at = from.address();
    uint64_t offset = at.offset();
    uint64_t base = 0;
    if (!at.is_null()) {
        Optional<uint64_t> known = base_alignment(at);
        if (!known)
            return unsupported(call, "the alignment of this address");
        base = *known;
    }
    /* (the alignment the address at this offset is known to have; a null
       pointer's any) */
    uint64_t known = base;
    if (offset)
        known = std::min(base, offset & -offset);
    bool aligned = at.is_null() || known >= *alignment;
    if (!aligned && base < *alignment) {
        if (id == BuiltinId::IsAligned)
            return stated(call, "cannot constant evaluate whether run-time "
                                "alignment is at least the requested one");
        return stated(call, "cannot constant evaluate the result of "
                            "adjusting alignment");
    }
    if (id == BuiltinId::IsAligned)
        return value(static_cast<uint64_t>(aligned));
    if (aligned)
        return from;
    uint64_t made = offset & ~(*alignment - 1);
    if (id == BuiltinId::AlignUp)
        made = (offset + *alignment - 1) & ~(*alignment - 1);
    auto root = root_type(at);
    if (!root)
        return unsupported(call, "the alignment of this address");
    auto size = context.layout(*root);
    if (!size || made > size->size)
        return unsupported(call, "an address past its object");
    return value(at.at_offset(static_cast<uint32_t>(made), made == size->size));
}

/* [impl.clang]: __builtin_assume_aligned(p, alignment[, offset]) is p where
   the object's alignment tells p - offset is so aligned */
Evaluated Evaluator::assumed_aligned(Expression call)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Evaluated from = prvalue(*next);
    if (!from)
        return from;
    Optional<uint64_t> alignment = asked_alignment(*++next);
    if (!alignment)
        return {};
    uint64_t less = 0;
    if (++next != arguments.end()) {
        Evaluated given = prvalue(*next);
        if (!given)
            return given;
        less = given.value;
    }
    ConstantAddress at = from.address();
    uint64_t offset = at.offset() - less;
    if (!at.is_null()) {
        Optional<uint64_t> known = base_alignment(at);
        if (!known)
            return unsupported(call, "the alignment of this address");
        if (*known < *alignment)
            return stated(call, "alignment of the base pointee object is less "
                                "than the asserted");
    } else {
        offset = 0 - less;
    }
    if (offset % *alignment)
        return stated(call, "offset of the aligned pointer is not a multiple "
                            "of the asserted alignment");
    return from;
}

} // namespace cplusplus::sema2
