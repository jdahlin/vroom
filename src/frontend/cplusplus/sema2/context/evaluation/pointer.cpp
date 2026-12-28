/*
 * pointer.cpp: arithmetic on pointers and their comparison
 * ([expr.add], [expr.rel], [expr.eq]) (evaluator.h).
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* [expr.add] */
Optional<Type> Evaluator::root_type(ConstantAddress at) const
{
    switch (at.base()) {
    case Base::Object: {
        auto place = memory.find(at.number());
        if (!place)
            return none_value;
        return context.bound_type(memory[*place].block.type);
    }
    case Base::Variable: {
        Type type = context.declaration(at.declaration()).as_variable()->type();
        if (auto reference = type.as_reference())
            return reference->referred();
        return type;
    }
    case Base::StringLiteral:
        return context.expression(at.string()).type();
    case Base::Temporary:
        return context.bound_type(memory.kept(at.number()).type);
    case Base::Null:
    case Base::Function:
    case Base::VirtualTable:
    case Base::Label:
    case Base::TypeInfo:
        break;
    }
    return none_value;
}

/* [expr.add] */
bool Evaluator::array_of(ConstantAddress at, Type element,
                         FoundSubobject &found)
{
    auto root = root_type(at);
    auto layout = context.layout(element);
    if (!root || !layout || !layout->size)
        return false;
    uint32_t offset = at.offset();
    if (at.is_past_end())
        offset -= static_cast<uint32_t>(layout->size);
    /* (a string literal's path is no union's: which evaluation it is of) */
    Optional<uint32_t> through;
    if (at.base() != Base::StringLiteral)
        through = at.union_path();
    return find_subobject(context, *root, offset, element, none_value, found,
                          through);
}

/* a pointer whose cast names no object at its place, `bytes` further on in
   the storage of the object it is into: known when the program is linked
   ([impl.clang]); past the storage's end nothing is known */
Evaluated Evaluator::displaced(Expression at, ConstantAddress from,
                               common::Int128 bytes)
{
    auto root = root_type(from);
    if (!root)
        return violated(Violation::None, at);
    auto whole = context.layout(*root);
    common::Int128 to = from.offset() + bytes;
    if (!whole || !bytes || to < 0 || to > whole->size)
        return violated(Violation::None, at);
    return value(from.at_offset(static_cast<uint32_t>(to), to == whole->size));
}

/* [expr.add]/4: "if P points to an array element i of an array object x
   with n elements, the expressions P + J and J + P ... point to the
   (possibly-hypothetical) array element i + j of x if 0 <= i + j <= n";
   /4's note: "an object that is not an array element is considered to
   belong to a single-element array for this purpose" */
Evaluated Evaluator::pointer_sum(Expression at, Type pointer,
                                 ConstantAddress from, common::Int128 elements)
{
    if (!elements)
        return value(from);
    if (numbers() && number_of(from)) {
        auto layout = context.layout(pointer.as_pointer()->pointee());
        if (!layout || !layout->size)
            return violated(Violation::None, at);
        return value(number_address(
            *number_of(from) + static_cast<uint64_t>(elements) * layout->size));
    }
    if (from.is_null())
        return stated(at, "cannot perform pointer arithmetic on null pointer");
    Type element = pointer.as_pointer()->pointee();
    /* (each element of an array of these is at one place) */
    if (auto layout = context.layout(element); layout && !layout->size)
        return value(from);
    FoundSubobject found;
    if (!array_of(from, element, found)) {
        if (from.base() == Base::Object && !memory.find(from.number()))
            return violated(Violation::OutsideLifetime, at);
        auto layout = context.layout(element);
        if (!layout)
            return violated(Violation::None, at);
        auto stride = static_cast<int64_t>(layout->size);
        return displaced(at, from, elements * stride);
    }
    auto size = static_cast<int64_t>(context.layout(element)->size);
    if (!found.count)
        return stated(at, "indexing of array without known bound is not "
                          "allowed in a constant expression");
    auto count = static_cast<int64_t>(*found.count);
    int64_t index = (int64_t{from.offset()} - found.first) / size;
    if (elements < -index || elements > count - index) {
        (void)violated(Violation::ElementRange, at);
        failure.value = ConstantValue::of_bits(
            static_cast<common::UInt128>(elements + index));
        failure.high = static_cast<uint64_t>(count);
        return {};
    }
    index += static_cast<int64_t>(elements);
    return value(from.at_offset(
        static_cast<uint32_t>(found.first + index * size), index == count));
}

/* [expr.add]/5.2: "if P and Q point to, respectively, array elements i and
   j of the same array object x, the expression P - Q has the value i - j" */
Evaluated Evaluator::pointer_difference(Expression at, Type pointer,
                                        ConstantAddress left,
                                        ConstantAddress right)
{
    bool numbered = numbers() && number_of(left) && number_of(right);
    bool same = left.same_place(right);
    auto layout = context.layout(pointer.as_pointer()->pointee());
    if (layout && !layout->size)
        return stated(at, "subtraction of pointers to a type of zero size");
    if (!numbered && !same && !left.same_object(right))
        return stated(at, "subtracted pointers are not elements of the same "
                          "array");
    /* ([impl.clang]: what is folded takes the bytes between) */
    if (!numbered && !folding() && !left.is_null()) {
        FoundSubobject of_left, of_right;
        Type element = pointer.as_pointer()->pointee();
        if (array_of(left, element, of_left) &&
            array_of(right, element, of_right) &&
            (of_left.first != of_right.first ||
             of_left.count != of_right.count))
            return stated(at, "subtracted pointers are not elements of the "
                              "same array");
    }
    if (same)
        return value(0);
    if (!layout)
        return unsupported(at, "a difference of these pointers");
    int64_t bytes = int64_t{left.offset()} - right.offset();
    if (numbered)
        bytes = static_cast<int64_t>(*number_of(left) - *number_of(right));
    return value(
        static_cast<uint64_t>(bytes / static_cast<int64_t>(layout->size)));
}

/* the object a reference of unknown binding refers to (locate_name()) */
bool Evaluator::unknown_reference(ConstantAddress address) const
{
    if (address.base() != Base::Variable)
        return false;
    Variable variable =
        *context.declaration(address.declaration()).as_variable();
    return static_cast<bool>(variable.type().as_reference());
}

/* [impl.clang] */
bool Evaluator::of_weak(ConstantAddress address) const
{
    if (address.base() != Base::Variable && address.base() != Base::Function)
        return false;
    Declaration of = context.declaration(address.declaration());
    const SymbolAttributes &asked = of.symbol_attributes();
    return asked.weak || (asked.weak_import && !of.is_defined());
}

bool Evaluator::of_alias(ConstantAddress address) const
{
    if (address.base() != Base::Variable && address.base() != Base::Function)
        return false;
    Declaration of = context.declaration(address.declaration());
    return static_cast<bool>(of.symbol_attributes().alias_of);
}

/* a pointer to `type` and where the subobject it designates, or is past the
   end of, begins */
Designated Evaluator::designated(ConstantAddress at, Type type) const
{
    Designated made{.offset = at.offset(), .type = type};
    if (auto layout = context.layout(type); layout && at.is_past_end())
        made.offset -= static_cast<uint32_t>(layout->size);
    return made;
}

/* the type of what a pointer designates, of one to void what it was converted
   from, when that is written */
static Optional<Type> pointed_to(Expression e)
{
    auto pointer = e.type().as_pointer();
    if (pointer && pointer->pointee().is_void())
        pointer = e.without_conversions().type().as_pointer();
    if (!pointer || pointer->pointee().is_void())
        return none_value;
    return pointer->pointee();
}

/* [expr.rel]/4: "if two pointers point to different non-static data members
   of the same object ... the pointer to the later declared member is required
   to compare greater ... provided neither member is a subobject of zero size
   and their class is not a union", "Otherwise, neither pointer is required to
   compare greater than the other": of a base class subobject and another;
   [impl.clang]: of members with different access too, as before P1847R4 */
Checked Evaluator::ordered(Expression at, ConstantAddress left,
                           ConstantAddress right)
{
    auto root = root_type(left);
    auto l = pointed_to(at.left());
    auto r = pointed_to(at.right());
    if (folding() || !root || !l || !r)
        return done;
    Divergence apart =
        divergence(context, *root, designated(left, *l), designated(right, *r));
    switch (apart) {
    case Divergence::None:
        return done;
    case Divergence::Bases:
        (void)stated(at, "comparison of addresses of subobjects of different "
                         "base classes has unspecified value");
        break;
    case Divergence::BaseAndMember:
        (void)stated(at, "comparison of address of base class subobject to "
                         "field has unspecified value");
        break;
    case Divergence::Access:
        (void)stated(at, "comparison of address of fields with differing "
                         "access specifiers has unspecified value");
        break;
    }
    return Failed{Failure::Diagnosed};
}

/* the bytes of a string literal's object, its terminating null among them */
class LiteralBytes
{
  public:
    LiteralBytes(const Context &context, Expression literal)
        : context(context), units(literal.string_units()),
          width(static_cast<uint32_t>(
              context.layout(literal.type().as_array()->element())->size))
    {
    }
    uint32_t size() const
    {
        return (units.count + 1) * width;
    }
    uint8_t operator[](uint32_t at) const
    {
        uint32_t unit = 0;
        if (at / width < units.count)
            unit = context.code_unit(units, at / width);
        return static_cast<uint8_t>(unit >> (8 * (at % width)));
    }

  private:
    const Context &context;
    StringUnits units;
    uint32_t width;
};

/* [expr.eq]/3, [expr.rel]/4 */
Evaluated Evaluator::pointer_comparison(Expression at, BinaryOperator op,
                                        ConstantAddress left,
                                        ConstantAddress right)
{
    bool equality =
        op == BinaryOperator::Equal || op == BinaryOperator::NotEqual;
    if (left.same_object(right) || (left.is_null() && right.is_null())) {
        uint32_t l = left.offset();
        uint32_t r = right.offset();
        bool holds = false;
        if (!equality && l != r && !ordered(at, left, right))
            return {};
        switch (op) {
        case BinaryOperator::Equal:
            holds = l == r;
            break;
        case BinaryOperator::NotEqual:
            holds = l != r;
            break;
        case BinaryOperator::Less:
            holds = l < r;
            break;
        case BinaryOperator::Greater:
            holds = l > r;
            break;
        case BinaryOperator::LessEqual:
            holds = l <= r;
            break;
        case BinaryOperator::GreaterEqual:
            holds = l >= r;
            break;
        default:
            return unsupported(at, "this operation on pointers");
        }
        return value(static_cast<uint64_t>(holds));
    }
    if (!equality)
        return stated(at, "comparison has unspecified value");
    if (of_weak(left) || of_weak(right))
        return stated(at, "comparison against address of weak declaration can "
                          "only be performed at runtime");
    /* ([impl.clang]: one with the null pointer too) */
    if (unknown_reference(left) || unknown_reference(right))
        return stated(at, "comparison has unspecified value");
    bool different = op == BinaryOperator::NotEqual;
    if (left.is_null() || right.is_null())
        return value(static_cast<uint64_t>(different));
    /* [impl.clang]: in a constant expression an alias is an object of its own,
       but clang leaves a comparison's value elsewhere to the program, where
       it is not */
    if (folding() && (of_alias(left) || of_alias(right)))
        return stated(at, "comparison has unspecified value");
    /* [impl.clang]: an array of unknown bound may be of no elements (a
       section's __start_ and __stop_), and an object of no bytes may be where
       another is */
    auto of_no_size = [&](ConstantAddress of) {
        if (of.base() != Base::Variable)
            return false;
        auto root = root_type(of);
        if (!root || !root->as_array())
            return false;
        auto layout = context.layout(*root);
        return !layout || !layout->size;
    };
    if (of_no_size(left) || of_no_size(right))
        return stated(at, "comparison of pointers to unrelated zero-sized "
                          "objects");
    /* [expr.eq]/3.1: "If one pointer represents the address of a complete
       object, and another pointer represents the address one past the last
       element of a different complete object, the result of the comparison
       is unspecified." */
    for (auto [end, begin] :
         {std::array{left, right}, std::array{right, left}}) {
        auto root = root_type(end);
        if (!root || !end.is_past_end() || begin.offset())
            continue;
        auto layout = context.layout(*root);
        if (layout && layout->size == end.offset())
            return stated(at, "comparison against pointer that points past "
                              "the end of a complete object has unspecified "
                              "value");
    }
    /* [lex.string]/13: "Whether all string literals are distinct (that is,
       are stored in nonoverlapping objects) ... is unspecified": two whose
       bytes differ where they would overlap are */
    if (left.base() == Base::StringLiteral &&
        right.base() == Base::StringLiteral) {
        LiteralBytes a(context, context.expression(left.string()));
        LiteralBytes b(context, context.expression(right.string()));
        uint32_t i = left.offset();
        uint32_t j = right.offset();
        uint32_t back = std::min(i, j);
        i -= back;
        j -= back;
        for (; i < a.size() && j < b.size(); i++, j++)
            if (a[i] != b[j])
                return value(static_cast<uint64_t>(different));
        return stated(at, "comparison of addresses of potentially "
                          "overlapping literals has unspecified value");
    }
    return value(static_cast<uint64_t>(different));
}

/* [expr.eq]/4: "Otherwise, if either is a pointer to a virtual member
   function, the result is unspecified"; two members of one union are equal */
Evaluated Evaluator::member_pointers_equal(Expression comparison, uint64_t left,
                                           uint64_t right)
{
    bool equal = left == right;
    if (left != 0 && right != 0) {
        Declaration a = context.member_of_value(left);
        Declaration b = context.member_of_value(right);
        auto f = a.as_function();
        auto g = b.as_function();
        if ((f && f->is_virtual()) || (g && g->is_virtual()))
            return violated(Violation::None, comparison);
        auto c = a.scope().owner()->as_class();
        if (!f && !g && a.scope() == b.scope() && c &&
            c->key() == ClassKey::Union)
            equal = true;
    }
    if (comparison.binary_operator() == BinaryOperator::NotEqual)
        equal = !equal;
    return value(static_cast<uint64_t>(equal));
}

/* [expr.add], [expr.rel], [expr.eq] */
Evaluated Evaluator::pointer_binary(Expression e, uint64_t left, uint64_t right)
{
    ConstantAddress l = ConstantAddress::from_value(left);
    ConstantAddress r = ConstantAddress::from_value(right);
    Type left_type = e.left().type();
    Type right_type = e.right().type();
    BinaryOperator op = e.binary_operator();
    bool pointers = left_type.as_pointer() && right_type.as_pointer();
    if (op != BinaryOperator::Add && op != BinaryOperator::Subtract)
        return pointer_comparison(e, op, l, r);
    if (pointers)
        return pointer_difference(e, left_type, l, r);
    Type pointer = left_type;
    Type integer = right_type;
    if (!left_type.as_pointer()) {
        pointer = right_type;
        integer = left_type;
        l = r;
        right = left;
    }
    /* (the operand's own type, converted to that of a difference) */
    Expression by = e.right();
    if (!left_type.as_pointer())
        by = e.left();
    if (by.kind() == ExpressionKind::Conversion &&
        by.conversion() == ConversionKind::Integral)
        integer = by.operand().type();
    common::Int128 elements = static_cast<int64_t>(right);
    if (!context.is_signed(integer.representation()))
        elements = right;
    if (op == BinaryOperator::Subtract)
        elements = -elements;
    return pointer_sum(e, pointer, l, elements);
}

} // namespace cplusplus::sema2

} // extern "C++"
