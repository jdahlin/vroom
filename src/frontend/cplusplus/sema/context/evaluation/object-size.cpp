/*
 * object-size.cpp: [impl.clang] __builtin_object_size: the bytes from a
 * pointer to the end of the object it points into, as far as the expression
 * itself says which object that is (evaluator.h).
 */
module;

#include <utility>
#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* what a pointer or a glvalue designates */
struct Evaluator::Extent {
    /* the size of the complete object; 0: of an object the expression does
       not tell (what a parameter points to) */
    uint64_t whole = 0;
    /* its place in the complete object */
    int64_t offset = 0;
    /* the subobject, an element of `bound` (one, where it is no element) */
    Type type;
    uint64_t bound = 1;
    int64_t index = 0;
    /* the complete object itself */
    bool complete = true;
    /* the subobject is known (no cast to another type in between) */
    bool designates = true;
    /* the subobject ends where the complete object does */
    bool last = true;
    /* the subobject is one the address of a value does not tell */
    bool untold = false;
    /* an element of a flexible array member, of as many as its object
       holds */
    bool flexible = false;
};

/* [impl.clang]: `member` ends its class: no data member is declared after it */
static bool ends_class(DataMember member)
{
    auto c = member.scope().owner()->as_class();
    if (!c || c->key() == ClassKey::Union)
        return true;
    Optional<DataMember> final_;
    for (Declaration d : c->members())
        if (auto m = d.as_data_member())
            final_ = *m;
    return final_ && *final_ == member;
}

/* [impl.clang]: clang's Expr::HasSideEffects, of what designates an object */
static bool has_effects(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Member:
        return has_effects(e.object());
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Materialize:
    case ExpressionKind::Unary:
        return has_effects(e.operand());
    case ExpressionKind::Binary:
    case ExpressionKind::Comma:
        return has_effects(e.left()) || has_effects(e.right());
    case ExpressionKind::Conditional:
        return has_effects(e.condition()) || has_effects(e.if_true()) ||
               has_effects(e.if_false());
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Assignment:
    case ExpressionKind::PostIncrement:
        return true;
    default:
        return false;
    }
}

/* [impl.clang]: it reads an object's value */
static bool reads_value(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::LvalueToRvalue:
        return true;
    case ExpressionKind::Member:
        return reads_value(e.object());
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
    case ExpressionKind::Unary:
        return reads_value(e.operand());
    case ExpressionKind::Binary:
    case ExpressionKind::Comma:
        return reads_value(e.left()) || reads_value(e.right());
    default:
        return has_effects(e);
    }
}

/* [impl.clang]: the base class subobject of type `to` of the object `derived`,
   of type `from`: the same complete object, from the base's place */
Optional<Evaluator::Extent> Evaluator::base_extent(Optional<Extent> derived,
                                                   Type from, Type to)
{
    auto class_ = from.as_class();
    auto base = to.as_class();
    if (!derived || !class_ || !base)
        return none_value;
    Class::BaseSubobjects subobjects = class_->find_base(*base);
    if (subobjects.count != 1 || subobjects.virtual_base)
        return none_value;
    Extent made = *derived;
    made.offset += static_cast<int64_t>(subobjects.first_offset);
    made.type = to;
    made.bound = 1;
    made.index = 0;
    made.last = false;
    made.complete = false;
    return made;
}

/* [impl.clang] */
Optional<Evaluator::Extent> Evaluator::extent_of(Expression glvalue)
{
    switch (glvalue.kind()) {
    case ExpressionKind::Name:
    case ExpressionKind::StringLiteral: {
        Type type = glvalue.type();
        if (glvalue.kind() == ExpressionKind::Name) {
            auto variable = glvalue.named().as_variable();
            if (!variable || variable->type().as_reference())
                return none_value;
            type = variable->type();
        }
        auto layout = context.layout(type);
        if (!layout)
            return none_value;
        uint64_t whole = layout->size;
        /* [ext:gnu_zero_length_array]: with the elements its initializer
           gives a flexible array member */
        if (glvalue.kind() == ExpressionKind::Name)
            if (auto initializer = glvalue.named().as_variable()->initializer())
                whole = std::max(
                    whole,
                    context.flexible_extent(type, *initializer).value_or(0));
        return Extent{.whole = whole, .type = type};
    }
    case ExpressionKind::Member: {
        DataMember member = glvalue.accessed_member();
        if (member.type().as_reference() || member.bit_width())
            return none_value;
        auto found = extent_of(glvalue.object());
        if (!found)
            return none_value;
        Extent object = *found;
        object.last = object.last &&
                      object.index + 1 == static_cast<int64_t>(object.bound);
        object.last = object.last && ends_class(member);
        object.offset += static_cast<int64_t>(member.offset());
        object.type = member.type();
        object.bound = 1;
        object.index = 0;
        object.complete = false;
        return object;
    }
    case ExpressionKind::Indirection:
        return pointer_extent(glvalue.operand());
    case ExpressionKind::Conversion:
        if (glvalue.conversion() == ConversionKind::Identity ||
            glvalue.conversion() == ConversionKind::Qualification)
            return extent_of(glvalue.operand());
        if (glvalue.conversion() == ConversionKind::DerivedToBase)
            return base_extent(extent_of(glvalue.operand()),
                               glvalue.operand().type(), glvalue.type());
        return none_value;
    default:
        return none_value;
    }
}

/* [impl.clang]: what `at`, a pointer to `pointee` into an object of type
   `root`, points to */
Optional<Evaluator::Extent> Evaluator::value_extent(ConstantAddress at,
                                                    Type root, Type pointee)
{
    auto layout = context.layout(root);
    if (!layout)
        return none_value;
    Extent made = {
        .whole = layout->size, .offset = at.offset(), .type = pointee};
    if (!at.offset() && !at.is_past_end() && same_object_type(root, pointee))
        return made;
    made.complete = false;
    FoundSubobject found;
    auto element = context.layout(pointee);
    if (!element || !array_of(at, pointee, found) || !found.count) {
        made.untold = true;
        return made;
    }
    made.bound = *found.count;
    made.index = (made.offset - int64_t{found.first}) /
                 static_cast<int64_t>(element->size);
    return made;
}

/* [impl.clang] */
Optional<Evaluator::Extent> Evaluator::pointer_extent(Expression pointer)
{
    auto points = pointer.type().as_pointer();
    if (!points)
        return none_value;
    switch (pointer.kind()) {
    case ExpressionKind::AddressOf:
        return extent_of(pointer.operand());
    /* (its left operand's effects are not asked for: a value they may have
       changed is not known) */
    case ExpressionKind::Comma:
        if (has_effects(pointer.left()) && reads_value(pointer.right()))
            return none_value;
        return pointer_extent(pointer.right());
    case ExpressionKind::Conversion:
        switch (pointer.conversion()) {
        case ConversionKind::ArrayToPointer: {
            auto found = extent_of(pointer.operand());
            if (!found)
                return none_value;
            Extent array = *found;
            auto type = array.type.as_array();
            if (!type || type->is_variable() || type->has_dependent_bound())
                return none_value;
            uint64_t bound = 0;
            if (type->has_bound()) {
                bound = type->bound();
            } else {
                /* [ext:gnu_zero_length_array] [impl.clang]: a flexible
                   array member's, of a known object */
                auto one = context.layout(type->element());
                if (!one || !one->size || !array.whole)
                    return none_value;
                auto from = static_cast<uint64_t>(array.offset);
                if (array.whole > from)
                    bound = (array.whole - from) / one->size;
                array.flexible = true;
            }
            array.last = array.last &&
                         array.index + 1 == static_cast<int64_t>(array.bound);
            array.type = type->element();
            array.bound = bound;
            array.index = 0;
            array.complete = false;
            return array;
        }
        case ConversionKind::Identity:
        case ConversionKind::Qualification:
        case ConversionKind::PointerToVoid:
            return pointer_extent(pointer.operand());
        case ConversionKind::DerivedToBase: {
            auto from = pointer.operand().type().as_pointer();
            if (!from)
                return none_value;
            return base_extent(pointer_extent(pointer.operand()),
                               from->pointee(), points->pointee());
        }
        case ConversionKind::Pointer:
        case ConversionKind::PointerFromVoid: {
            auto found = pointer_extent(pointer.operand());
            if (!found)
                return none_value;
            Extent from = *found;
            from.designates = false;
            from.type = points->pointee();
            return from;
        }
        default:
            break;
        }
        break;
    case ExpressionKind::Binary: {
        bool subtract = pointer.binary_operator() == BinaryOperator::Subtract;
        if (!subtract && pointer.binary_operator() != BinaryOperator::Add)
            return none_value;
        Expression base = pointer.left();
        Expression count = pointer.right();
        if (!base.type().as_pointer())
            std::swap(base, count);
        auto found = pointer_extent(base);
        auto layout = context.layout(points->pointee());
        if (!found || !layout)
            return none_value;
        Extent from = *found;
        Evaluated moved = prvalue(count);
        if (!moved)
            return none_value;
        auto by = static_cast<int64_t>(moved.value);
        if (by > INT32_MAX || by < INT32_MIN)
            return none_value;
        if (subtract)
            by = -by;
        from.index += by;
        from.offset += by * static_cast<int64_t>(layout->size);
        from.complete = false;
        return from;
    }
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
    case ExpressionKind::LvalueToRvalue: {
        /* a pointer whose value is known */
        Evaluated known = prvalue(pointer);
        Optional<Type> root;
        if (known)
            root = root_type(known.address());
        if (!root && pointer.kind() != ExpressionKind::LvalueToRvalue)
            return none_value;
        if (!root)
            break;
        return value_extent(known.address(), *root, points->pointee());
    }
    default:
        return none_value;
    }
    /* a pointer whose object the expression does not tell */
    return Extent{.type = points->pointee()};
}

/* [impl.clang]: an object the operand does not tell: the largest size, or
   the least of the kinds that ask for a minimum, where the operand has
   effects; else no constant (run-time code has the same answer) */
Evaluated Evaluator::unknown_size(Expression call, Expression pointer,
                                  uint64_t kind)
{
    if (!has_effects(pointer))
        return violated(Violation::None, call);
    if (kind & 2)
        return value(0);
    return value(~uint64_t{0} >> (64 - context.pointer_layout().size * 8));
}

/* [impl.clang]: what is inlined may make a number of `operand`, which only its
   value is asked of (a pointer is not asked about again) */
bool Evaluator::asked_when_inlined(Expression operand) const
{
    Type type = operand.type();
    if (!type.is_arithmetic() && !type.as_enumeration())
        return false;
    auto layout = context.layout(type);
    if (!layout || layout->size > 8)
        return false;
    const OperandEffects effects = operand_effects(operand);
    return !effects.side_effects && !effects.calls && !effects.unknown;
}

/* [impl.clang]: the value of a call of it; one with no answer is no constant
   expression */
Evaluated Evaluator::object_size(Expression call)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression pointer = *next;
    Evaluated kind = prvalue(*++next);
    if (!kind)
        return kind;
    return bytes_left(call, pointer, kind.value);
}

/* [impl.clang], -fstrict-flex-arrays: whether a last array member of `bound`
   elements may have more */
bool Evaluator::may_have_more(uint64_t bound) const
{
    switch (context.strict_flexible_arrays()) {
    case 0:
        return true;
    case 1:
        return bound <= 1;
    case 2:
        return !bound;
    default:
        return false;
    }
}

Evaluated Evaluator::bytes_left(Expression call, Expression pointer,
                                uint64_t kind)
{
    /* (the outermost casts change nothing: the object is asked) */
    while (pointer.kind() == ExpressionKind::Conversion &&
           pointer.operand().type().as_pointer())
        pointer = pointer.operand();
    auto found = pointer_extent(pointer);
    if (!found)
        return unknown_size(call, pointer, kind);
    if (found->offset < 0)
        return value(0);
    uint64_t end = found->whole;
    /* bit 0: of the closest surrounding subobject; bit 1: a minimum is
       asked for, not a maximum */
    bool closest = (kind & 1) != 0;
    bool minimum = (kind & 2) != 0;
    if (closest && found->untold)
        return unsupported(call, "the object size of this pointer's value");
    if (!closest || found->complete || !found->designates) {
        if ((closest && minimum && !found->complete) || !end)
            return unknown_size(call, pointer, kind);
    } else {
        /* [impl.clang]: a flexible array member has no minimum */
        if (found->flexible && minimum)
            return value(0);
        /* a last array member may be one of more elements than declared
           (-fstrict-flex-arrays), where the object's own size is not known */
        if (!found->whole && found->last && !minimum &&
            may_have_more(found->bound))
            return unknown_size(call, pointer, kind);
        auto layout = context.layout(found->type);
        if (!layout)
            return unknown_size(call, pointer, kind);
        uint64_t left = 0;
        if (found->index >= 0 &&
            static_cast<uint64_t>(found->index) < found->bound)
            left = found->bound - static_cast<uint64_t>(found->index);
        end = static_cast<uint64_t>(found->offset) + layout->size * left;
    }
    auto start = static_cast<uint64_t>(found->offset);
    if (end <= start)
        return value(0);
    return value(end - start);
}

} // namespace cplusplus::sema

} // extern "C++"
