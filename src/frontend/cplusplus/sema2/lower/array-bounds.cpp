/*
 * array-bounds.cpp: [ext:clang_array_bounds] -fsanitize=array-bounds with
 * -fsanitize-trap: an index into an array whose bound is known is compared
 * with it, and one outside traps.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Value;

/* [impl.clang], -fstrict-flex-arrays: whether `array` may have more elements
   than its bound: the last member of a class, of so few that the option lets
   it be a flexible array member; or none ([ext:gnu_zero_length_array]) */
bool Lowering::may_be_flexible(Expression array) const
{
    ArrayType type = *array.type().as_array();
    int strict = back_end.strict_flexible_arrays();
    if (type.is_variable() || strict == 3)
        return false;
    if (!type.bound())
        return true;
    if (strict == 2 || (strict == 1 && type.bound() > 1) ||
        array.kind() != ExpressionKind::Member)
        return false;
    DataMember member = array.accessed_member();
    Class of = *array.object().type().as_class();
    if (of.key() == ClassKey::Union && type.bound() == 1)
        return true;
    Optional<DataMember> last;
    for (Declaration d : of.members())
        if (auto each = d.as_data_member())
            last = each;
    return last == member;
}

/* the address of `e`, whose object is read, written, has a member named or
   is an array with an element named: the element past an array's last is none
   ([expr.add]/4) */
Value Lowering::accessed_address(Expression e, FunctionBuilder &b)
{
    if (!checks_bounds)
        return address(e, b);
    Expression accessed = e;
    while (true) {
        if (accessed.kind() == ExpressionKind::Comma)
            accessed = accessed.right();
        else if (accessed.kind() == ExpressionKind::Conversion &&
                 (accessed.conversion() == ConversionKind::Identity ||
                  accessed.conversion() == ConversionKind::Qualification))
            accessed = accessed.operand();
        else
            break;
    }
    if (!accessed.is_array_element())
        return address(e, b);
    Restore<Optional<Expression>> now(accessed_sum, accessed.operand());
    return address(e, b);
}

/* the address of `e`, *(E1 + E2): where that is E1[E2] ([expr.sub]/1), an
   array E1 is one with an element named */
Value Lowering::element_address(Expression e, FunctionBuilder &b)
{
    Expression sum = e.operand();
    if (!checks_bounds || !e.is_array_element() ||
        sum.kind() != ExpressionKind::Binary)
        return expression(sum, b);
    Restore<Optional<Expression>> now(subscripted, sum.left());
    return expression(sum, b);
}

/* [conv.array]/1: the address of the first element of `e`'s operand; "end =
   m[3]" of three rows accesses none */
Value Lowering::array_address(Expression e, FunctionBuilder &b)
{
    if (subscripted == e)
        return accessed_address(e.operand(), b);
    return address(e.operand(), b);
}

/* `sum` adds `index` to (or takes it from) a pointer: where that is an
   array's first element, the index is within the bound, or is the bound
   where the element is not accessed */
void Lowering::check_bounds(Expression sum, Value index, FunctionBuilder &b)
{
    Expression pointer = sum.left();
    if (pointer.kind() != ExpressionKind::Conversion ||
        pointer.conversion() != ConversionKind::ArrayToPointer)
        return;
    Expression array = pointer.operand();
    ArrayType type = *array.type().as_array();
    if ((!type.has_bound() && !type.is_variable()) || may_be_flexible(array))
        return;
    bool accessed = accessed_sum == sum;
    Value bound;
    if (type.has_bound()) {
        uint64_t last = type.bound();
        if (accessed)
            last--;
        if (auto known = constant(sum.right());
            known && sum.binary_operator() == BinaryOperator::Add &&
            static_cast<uint64_t>(*known) <= last)
            return;
        bound = b.integer(vir::Type::I64, static_cast<int64_t>(type.bound()));
    } else {
        for (const VariableCount &held : variable_counts)
            if (held.bound == type.variable_bound())
                bound = b.load(held.count);
    }
    if (sum.binary_operator() == BinaryOperator::Subtract)
        index = b.negate(index);
    check_index(index, bound, accessed, b);
}

/* `index` is below `bound`, or the same unless the element is `accessed`; a
   trap otherwise */
void Lowering::check_index(Value index, Value bound, bool accessed,
                           FunctionBuilder &b)
{
    if (!checks_bounds)
        return;
    Compare within = Compare::Le;
    if (accessed)
        within = Compare::Lt;
    auto inside = b.label();
    auto outside = b.label();
    b.branch_if(b.compare(within, index, bound, false), inside, outside);
    b.place(outside);
    b.trap();
    b.place(inside);
}

} // namespace cplusplus::sema2

} // extern "C++"
