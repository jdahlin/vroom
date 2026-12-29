/*
 * vector-conversions.cpp: [ext:gnu_vector_size],
 * [ext:clang_ext_vector_type]: the casts to and from vectors, the lists
 * that initialize them, and __builtin_convertvector.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :rules_conversion;
import :rules_declaration;
import :rules_initialization;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema2
{

/* the bytes of a vector type's lanes, or of a scalar */
static uint64_t lanes_size(Context &context, Type type)
{
    if (auto vector = type.as_vector())
        return context.layout(vector->element())->size * vector->lanes();
    return context.layout(type)->size;
}

/* `value`, a prvalue, one of whose type and `result` is a vector type.
   [impl.clang]: a static_cast converts as an initialization does; a
   reinterpret_cast takes the bytes, of a vector or an integer of the same
   size; the cast notation does the first of these that it can, but an
   extended vector gets a scalar in every lane */
Analysed<Expression> ExpressionRules::vector_cast(Location at, Type to,
                                                  Expression value,
                                                  WrittenCast kinds)
{
    Type from = value.type().unqualified();
    Type result = to.unqualified();
    auto x = from.as_vector();
    auto y = result.as_vector();
    if (kinds == WrittenCast::Const)
        return no_cast(at, kinds, value, to);
    if (from == result)
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::Identity, kinds);
    if (cast_by_static(kinds) && !x && y->is_extended()) {
        if (!from.is_arithmetic())
            return no_cast(at, kinds, value, to);
        return vector_operand(at, value, *y, true);
    }
    bool converts = x && y && context.vector_bits_convert(from, result);
    if (kinds == WrittenCast::Static && !converts)
        return no_cast(at, kinds, value, to);
    /* (a vector of bool holds a bit a lane, the rest unspecified) */
    for (Type side : {from, result})
        if (auto vector = side.as_vector(); vector && is_bool_vector(*vector))
            return context.not_yet(at, "ext:clang_ext_vector_type",
                                   "a cast of a vector of bool");
    if ((!x && !from.is_integral()) || (!y && !result.is_integral())) {
        if (result.as_pointer())
            return context.ill_formed(at, "expr.static.cast",
                                      "cannot cast from type '{}' to pointer "
                                      "type '{}'",
                                      value.type(), to);
        return no_cast(at, kinds, value, to);
    }
    /* (of the lanes: 12 of 2 bytes are 24, though the vector has 32) */
    if (lanes_size(context, from) != lanes_size(context, result)) {
        const char *source = "scalar";
        const char *destination = "scalar";
        if (x)
            source = "vector";
        if (y)
            destination = "vector";
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "{} from {} '{}' to {} '{}' of different "
                                  "size",
                                  cast_spelling(kinds), source, value.type(),
                                  destination, to);
    }
    return new (context) ConversionExpression(
        at, value, result, ConversionKind::VectorBits, kinds);
}

/* [ext:clang_convertvector]: "The first argument ... the vector to
   convert"; each lane converted to the element type of `to`, a vector type
   of as many */
Analysed<Expression>
ExpressionRules::convert_vector(ClangConvertvectorExpression written)
{
    auto operand = expression(syntax::converted_vector(written));
    auto to = DeclarationRules(context).only_type_id(written.type_id());
    if (auto poison = poisoned(operand, to))
        return *poison;
    Location at = context.location(written);
    std::array operands = {*operand};
    if (to->is_dependent() || operand->is_type_dependent())
        return made_dependent(
            at, DependentForm::Cast,
            static_cast<uint8_t>(WrittenCast::ConvertVector),
            CheckedSpan<const Expression>(operands.data(), operands.size()),
            *to);
    return convert_vector(at, *to, *operand);
}

Analysed<Expression> ExpressionRules::convert_vector(Location at, Type to,
                                                     Expression operand)
{
    auto value = InitializationRules(context).pointer_value(operand);
    if (!value)
        return value.failure();
    Type result = context.unqualified(to);
    auto from = value->type().unqualified().as_vector();
    auto into = result.as_vector();
    if (!from || !into)
        return context.ill_formed(at, "ext:clang_convertvector",
                                  "arguments to __builtin_convertvector must "
                                  "be vectors");
    if (from->lanes() != into->lanes())
        return context.ill_formed(at, "ext:clang_convertvector",
                                  "arguments to __builtin_convertvector must "
                                  "have the same number of elements");
    for (VectorType vector : {*from, *into})
        if (Checked known = vector_lanes_known(at, vector); !known)
            return known.failure();
    std::array operands = {*value};
    return new (context) VectorOperationNode(
        at, VectorOperator::Convert, result,
        CheckedSpan<const Expression>(operands.data(), operands.size()));
}

} // namespace cplusplus::sema2

} // extern "C++"
