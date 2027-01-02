/*
 * vector-builtins.cpp: clang's builtins that work on vectors lane by lane or
 * over the lanes, most of them on scalars too ([ext:clang_builtin_functions]),
 * and the x86-64 instructions' builtins,
 * which its headers call.
 */
module;

#include <cstddef>
#include <array>
#include <bit>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_expression;
import :rules_initialization;
import :rules_conversion;
import :context;

extern "C++" {

namespace cplusplus::sema
{

Optional<VectorOperator> ExpressionRules::builtin_vector_operator(BuiltinId id)
{
    switch (id) {
    case BuiltinId::ElementwiseMin:
        return VectorOperator::Minimum;
    case BuiltinId::ElementwiseMax:
        return VectorOperator::Maximum;
    case BuiltinId::ElementwiseAbs:
        return VectorOperator::Absolute;
    case BuiltinId::ElementwiseAddSat:
        return VectorOperator::AddSaturated;
    case BuiltinId::ElementwiseSubSat:
        return VectorOperator::SubtractSaturated;
    case BuiltinId::ElementwiseFma:
        return VectorOperator::MultiplyAdd;
    case BuiltinId::ElementwiseSqrt:
        return VectorOperator::SquareRoot;
    case BuiltinId::ElementwiseFshl:
        return VectorOperator::FunnelLeft;
    case BuiltinId::ElementwiseFshr:
        return VectorOperator::FunnelRight;
    case BuiltinId::ElementwisePopcount:
        return VectorOperator::PopulationCount;
    case BuiltinId::ElementwiseBitreverse:
        return VectorOperator::BitReverse;
    case BuiltinId::ElementwiseClzg:
        return VectorOperator::LeadingZeros;
    case BuiltinId::ElementwiseCtzg:
        return VectorOperator::TrailingZeros;
    case BuiltinId::ReduceAdd:
        return VectorOperator::ReduceAdd;
    case BuiltinId::ReduceMul:
        return VectorOperator::ReduceMultiply;
    case BuiltinId::ReduceAnd:
        return VectorOperator::ReduceAnd;
    case BuiltinId::ReduceOr:
        return VectorOperator::ReduceOr;
    case BuiltinId::ReduceXor:
        return VectorOperator::ReduceXor;
    case BuiltinId::ReduceMin:
        return VectorOperator::ReduceMinimum;
    case BuiltinId::ReduceMax:
        return VectorOperator::ReduceMaximum;
    default:
        return none_value;
    }
}

namespace
{

/* the element types an operation takes */
enum class LaneClass : uint8_t { Any, Integer, Floating, Signed };

struct OperandRule {
    LaneClass lanes = LaneClass::Integer;
    bool reduces = false;
};

OperandRule operand_rule(VectorOperator op)
{
    switch (op) {
    case VectorOperator::Minimum:
    case VectorOperator::Maximum:
        return {.lanes = LaneClass::Any};
    case VectorOperator::Absolute:
        return {.lanes = LaneClass::Signed};
    case VectorOperator::MultiplyAdd:
    case VectorOperator::SquareRoot:
        return {.lanes = LaneClass::Floating};
    case VectorOperator::ReduceMinimum:
    case VectorOperator::ReduceMaximum:
        return {.lanes = LaneClass::Any, .reduces = true};
    case VectorOperator::ReduceAdd:
    case VectorOperator::ReduceMultiply:
    case VectorOperator::ReduceAnd:
    case VectorOperator::ReduceOr:
    case VectorOperator::ReduceXor:
        return {.lanes = LaneClass::Integer, .reduces = true};
    default:
        return {.lanes = LaneClass::Integer};
    }
}

bool has_half_code(VectorOperator op)
{
    return op == VectorOperator::MultiplyAdd ||
           op == VectorOperator::SquareRoot || op == VectorOperator::Minimum ||
           op == VectorOperator::Maximum;
}

const char *wanted_lanes(OperandRule rule)
{
    if (rule.reduces && rule.lanes == LaneClass::Any)
        return "a vector type";
    if (rule.reduces && rule.lanes == LaneClass::Floating)
        return "a vector of floating-point types";
    if (rule.reduces)
        return "a vector of integer types";
    switch (rule.lanes) {
    case LaneClass::Any:
        return "a vector, integer or floating-point type";
    case LaneClass::Integer:
        return "a scalar or vector of integer types";
    case LaneClass::Floating:
        return "a scalar or vector of floating-point types";
    case LaneClass::Signed:
        return "a scalar or vector of signed integer or floating-point types";
    }
    return "";
}

bool takes(const Context &context, LaneClass wanted, Type element)
{
    bool floating = element.is_floating_point();
    switch (wanted) {
    case LaneClass::Any:
        return floating || element.is_integral();
    case LaneClass::Integer:
        return element.is_integral();
    case LaneClass::Floating:
        return floating;
    case LaneClass::Signed:
        return floating ||
               (element.is_integral() &&
                element.fundamental_type() != FundamentalType::Bool &&
                context.is_signed(element.fundamental_type()));
    }
    return false;
}

} // namespace

/* the operands, prvalues of one type */
Checked ExpressionRules::vector_builtin_operands(
    Location place, const ScratchFrame<Expression> &arguments,
    ScratchFrame<Expression> &values)
{
    for (Expression argument : arguments) {
        auto value = InitializationRules(context).pointer_value(argument);
        if (!value)
            return value.failure();
        Type type = value->type().unqualified();
        if (type.is_enumeration())
            return context.not_yet(place, "ext:clang_builtin_functions",
                                   "a vector builtin of an enumeration's "
                                   "value");
        values.append(*value);
    }
    return done;
}

/* ... and that type, which `rule` takes; of the first `alike` operands */
static Analysed<Type> lane_type(Context &context, Location place,
                                OperandRule rule,
                                const ScratchFrame<Expression> &values,
                                uint32_t alike)
{
    Type type = context.unqualified(values[0].type());
    Type element = type;
    auto vector = type.as_vector();
    if (vector)
        element = vector->element();
    /* (clang takes an unscoped enumeration's lanes as integers: not yet) */
    if (element.is_enumeration())
        return context.not_yet(place, "ext:clang_builtin_functions",
                               "a vector builtin of an enumeration's value");
    /* (a scalar bool has no lesser: clang) */
    bool wrong =
        !takes(context, rule.lanes, element) || (rule.reduces && !vector) ||
        (!vector && rule.lanes == LaneClass::Any && element.is_integral() &&
         element.fundamental_type() == FundamentalType::Bool);
    if (wrong)
        return context.ill_formed(place, "ext:clang_builtin_functions",
                                  "1st argument must be {} (was '{}')",
                                  wanted_lanes(rule), values[0].type());
    for (uint32_t i = 1; i < alike; i++)
        if (!(context.unqualified(values[i].type()) == type))
            return context.ill_formed(
                place, "ext:clang_builtin_functions",
                "arguments are of different types ('{}' vs '{}')",
                values[0].type(), values[i].type());
    return type;
}

/* the definitions have a function of this type of a lane */
static bool has_lane_function(FundamentalType type)
{
    switch (type) {
    case FundamentalType::Bool:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
    case FundamentalType::BitPreciseInt:
    case FundamentalType::UnsignedBitPreciseInt:
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
    case FundamentalType::Bfloat16:
    case FundamentalType::Fp16:
        return false;
    default:
        return true;
    }
}

Checked ExpressionRules::defined_builtin_call(
    Location place, Name name, const LookupResult &found,
    const ScratchFrame<Expression> &arguments,
    const ScratchFrame<SyntaxElement> &written, Location closing)
{
    if (!context.has_builtins() || found.empty() ||
        !context.module_units().is_builtin(found.first()->index()))
        return done;
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    const auto *row = frontend::lane_builtin({spelled, length});
    BuiltinDescriptor builtin{.least = 1, .most = 1};
    if (row) {
        builtin = {
            .spelling = row->name, .least = row->least, .most = row->most};
    } else {
        /* (the other bodies' declarations say all of their arguments) */
        const auto *body = frontend::builtin_body({spelled, length});
        if (!body || !body->cxx.constant)
            return done;
        builtin.spelling = body->spelling;
    }
    if (!builtin.takes(arguments.size()))
        return wrong_argument_count(builtin, arguments.size(), written,
                                    closing);
    if (!row) {
        ScratchFrame<Type> types(context.scratch);
        return BuiltinSignatures(context, builtin, place, arguments, types)
            .unsigned_operand();
    }
    ScratchFrame<Expression> values(context.scratch);
    if (Checked made = vector_builtin_operands(place, arguments, values); !made)
        return made;
    OperandRule rule{.reduces = row->form != frontend::LaneForm::Each};
    if (row->operand == frontend::LaneOperand::Floating)
        rule.lanes = LaneClass::Floating;
    const bool scales = row->name == frontend::lane_scale;
    uint32_t alike = values.size();
    if (scales || rule.reduces)
        alike = 1;
    auto type = lane_type(context, place, rule, values, alike);
    if (!type)
        return type.failure();
    Type element = *type;
    if (auto vector = type->as_vector())
        element = vector->element();
    if (!has_lane_function(element.fundamental_type()))
        return context.not_yet(place, "ext:clang_builtin_functions",
                               "this builtin of such lanes");
    if (!scales)
        return done;
    Type by = context.unqualified(values[1].type());
    uint32_t lanes = 0; /* (none: a scalar) */
    uint32_t exponents = 0;
    if (auto vector = type->as_vector())
        lanes = vector->lanes();
    if (auto vector = by.as_vector()) {
        exponents = vector->lanes();
        by = vector->element();
    }
    if (!by.is_integral())
        return context.ill_formed(place, "ext:clang_builtin_functions",
                                  "2nd argument must be a scalar or vector of "
                                  "integer types (was '{}')",
                                  values[1].type());
    if (lanes != exponents)
        return context.ill_formed(place, "ext:clang_builtin_functions",
                                  "vector operands do not have the same number "
                                  "of elements ('{}' and '{}')",
                                  values[0].type(), values[1].type());
    return done;
}

Analysed<Expression>
ExpressionRules::lane_builtin(Location place, VectorOperator op,
                              const ScratchFrame<Expression> &arguments)
{
    ScratchFrame<Expression> values(context.scratch);
    if (Checked made = vector_builtin_operands(place, arguments, values); !made)
        return made.failure();
    const OperandRule rule = operand_rule(op);
    auto lanes = lane_type(context, place, rule, values, values.size());
    if (!lanes)
        return lanes.failure();
    const Type type = *lanes;
    Type element = type;
    auto vector = type.as_vector();
    if (vector)
        element = vector->element();
    /* (of half lanes the back end has code for the operations clang's
       headers use) */
    if (is_half_format(element.representation()) &&
        element.is_floating_point() && !has_half_code(op))
        return context.not_yet(place, "ext:clang_builtin_functions",
                               "a vector builtin of _Float16 or __bf16");
    if (vector)
        if (Checked known = vector_lanes_known(place, *vector); !known)
            return known.failure();
    Type result = type;
    if (rule.reduces)
        result = element;
    return new (context) VectorOperationNode(place, op, result, values.span());
}

/* [ext:clang_builtin_functions]: "The first two arguments ... are vectors that
   have the same element type.  The remaining arguments ... are a list of
   integers that specify the elements indices of the first two vectors";
   [impl.clang]: the vectors are of one type, -1 is any lane */
Analysed<Expression>
ExpressionRules::shuffle_builtin(Location place,
                                 const ScratchFrame<Expression> &arguments)
{
    if (arguments.size() == 2)
        return context.not_yet(place, "ext:clang_shufflevector",
                               "__builtin_shufflevector with a mask vector");
    std::array<Expression, 2> vectors = {arguments[0], arguments[1]};
    for (Expression &operand : vectors) {
        auto value = InitializationRules(context).pointer_value(operand);
        if (!value)
            return value.failure();
        operand = *value;
    }
    Type type = context.unqualified(vectors[0].type());
    auto of = type.as_vector();
    auto second = vectors[1].type().unqualified().as_vector();
    if (!of || !second)
        return context.ill_formed(place, "ext:clang_shufflevector",
                                  "first two arguments to "
                                  "'__builtin_shufflevector' must be vectors");
    if (!(of->element() == second->element()) || of->lanes() != second->lanes())
        return context.ill_formed(place, "ext:clang_shufflevector",
                                  "first two arguments to "
                                  "'__builtin_shufflevector' must have the "
                                  "same type");
    if (is_bool_vector(*of))
        return context.not_yet(place, "ext:clang_shufflevector",
                               "a shuffle of a vector of bool");
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(vectors[0]);
    operands.append(vectors[1]);
    ConstantExpressionRules rules(context);
    Type index_type = Type::fundamental(FundamentalType::LongLongInt);
    for (uint32_t i = 2; i < arguments.size(); i++) {
        Expression index = arguments[i];
        if (!index.is_prvalue())
            index = new (context) LvalueToRvalue{index};
        bool integral = index.type().is_integral() ||
                        index.type().is_unscoped_enumeration();
        Optional<uint64_t> lane;
        if (integral) {
            auto value = rules.evaluate(
                index, ConstantExpressionRules::Report::Refusals);
            if (!value)
                return value.failure();
            if (*value)
                lane = (**value).low;
        }
        if (!lane)
            return context.ill_formed(arguments[i].where(),
                                      "ext:clang_shufflevector",
                                      "index for __builtin_shufflevector must "
                                      "be a constant integer");
        if (*lane != ~uint64_t{0} && *lane >= uint64_t{2} * of->lanes())
            return context.ill_formed(
                arguments[i].where(), "ext:clang_shufflevector",
                "index for __builtin_shufflevector must be less than the "
                "total number of vector elements");
        operands.append(new (context) LiteralExpression(
            place, index_type, *lane, LiteralCategory::Integer));
    }
    uint32_t lanes = arguments.size() - 2;
    if (lanes == of->lanes())
        return new (context) VectorOperationNode(place, VectorOperator::Shuffle,
                                                 type, operands.span());
    /* (a vector of another length has a layout for a power of two) */
    if (!std::has_single_bit(lanes))
        return context.not_yet(place, "ext:clang_shufflevector",
                               "a shuffle to this number of lanes");
    return new (context) VectorOperationNode(
        place, VectorOperator::Shuffle,
        context.vector_of(of->element(), lanes, of->is_extended()),
        operands.span());
}

/* [ext:clang_builtin_functions]: a store or a load past the caches; the hint
   alone is not in the code */
Analysed<Expression>
ExpressionRules::nontemporal_builtin(Location place, bool store,
                                     const ScratchFrame<Expression> &arguments)
{
    Expression pointer = arguments[arguments.size() - 1];
    auto value = InitializationRules(context).pointer_value(pointer);
    if (!value)
        return value.failure();
    auto pointed = value->type().as_pointer();
    if (!pointed ||
        (!pointed->pointee().is_scalar() && !pointed->pointee().as_vector()))
        return context.ill_formed(
            place, "ext:clang_builtin_functions",
            "address argument to nontemporal builtin must be a pointer to "
            "integer, float, pointer, or a vector of such types ('{}' "
            "invalid)",
            value->type());
    Expression object =
        new (context) Indirection(place, *value, pointed->pointee());
    if (!store)
        return InitializationRules(context).pointer_value(object);
    auto stored = assignment_values(place, none_value, object, arguments[0]);
    if (!stored)
        return stored.failure();
    return new (context) ConversionExpression(
        place, *stored, Type::fundamental(FundamentalType::Void),
        ConversionKind::ToVoid, WrittenCast::Implicit);
}

/* one type of an x86 builtin's signature, at `next`: a letter, `*` and `^` a
   pointer to (const) the next, a digit n a vector of 2^n bytes of it */
static Type signature_type(Context &context, const char *&next)
{
    char letter = *next++;
    if (letter == '*' || letter == '^') {
        Type pointee = signature_type(context, next);
        if (letter == '^')
            pointee = pointee.qualified({.const_ = true});
        return context.pointer_to(pointee);
    }
    /* (':', after '9': 1024 bytes) */
    if (letter >= '0' && letter <= ':') {
        Type element = signature_type(context, next);
        auto bytes = uint32_t{1} << (letter - '0');
        auto size = static_cast<uint32_t>(context.layout(element)->size);
        return context.vector_of(element, bytes / size, false);
    }
    struct Letter {
        char letter;
        FundamentalType type;
        /* a vector of 16 bytes of it */
        bool vector = false;
    };
    static constexpr std::array<Letter, 29> letters = {{
        {.letter = 'v', .type = FundamentalType::Void},
        {.letter = 'b', .type = FundamentalType::Bool},
        {.letter = 'c', .type = FundamentalType::Char},
        {.letter = 'a', .type = FundamentalType::SignedChar},
        {.letter = 'C', .type = FundamentalType::UnsignedChar},
        {.letter = 'N', .type = FundamentalType::ShortInt},
        {.letter = 'h', .type = FundamentalType::UnsignedShortInt},
        {.letter = 'i', .type = FundamentalType::Int},
        {.letter = 'u', .type = FundamentalType::UnsignedInt},
        {.letter = 'l', .type = FundamentalType::LongInt},
        {.letter = 'L', .type = FundamentalType::UnsignedLongInt},
        {.letter = 'w', .type = FundamentalType::LongLongInt},
        {.letter = 'W', .type = FundamentalType::UnsignedLongLongInt},
        {.letter = 'f', .type = FundamentalType::Float},
        {.letter = 'd', .type = FundamentalType::Double},
        {.letter = 'x', .type = FundamentalType::Float16},
        {.letter = 'y', .type = FundamentalType::Fp16},
        {.letter = 'g', .type = FundamentalType::Bfloat16},
        {.letter = 'r', .type = FundamentalType::Externref},
        {.letter = 'F', .type = FundamentalType::Float, .vector = true},
        {.letter = 'E', .type = FundamentalType::Double, .vector = true},
        {.letter = 'B', .type = FundamentalType::Char, .vector = true},
        {.letter = 'U', .type = FundamentalType::UnsignedChar, .vector = true},
        {.letter = 'H', .type = FundamentalType::ShortInt, .vector = true},
        {.letter = 'G',
         .type = FundamentalType::UnsignedShortInt,
         .vector = true},
        {.letter = 'I', .type = FundamentalType::Int, .vector = true},
        {.letter = 'Q', .type = FundamentalType::LongLongInt, .vector = true},
        /* p, P: void *; s, S: char * */
        {.letter = 'p', .type = FundamentalType::Void},
        {.letter = 's', .type = FundamentalType::Char},
    }};
    for (Letter known : letters) {
        if (known.letter != letter)
            continue;
        Type type = Type::fundamental(known.type);
        if (known.vector) {
            auto size = static_cast<uint32_t>(context.layout(type)->size);
            return context.vector_of(type, 16 / size, false);
        }
        if (letter == 'p' || letter == 's')
            return context.pointer_to(type);
        return type;
    }
    if (letter == 'P' || letter == 'S') {
        FundamentalType pointee = FundamentalType::Void;
        if (letter == 'S')
            pointee = FundamentalType::Char;
        return context.pointer_to(
            Type::fundamental(pointee).qualified({.const_ = true}));
    }
    VBUG("a letter no x86 builtin's signature has");
}

Type ExpressionRules::x86_builtin_signature(const BuiltinDescriptor &builtin,
                                            ScratchFrame<Type> &parameters)
{
    const char *next = builtin.signature;
    Type returns = signature_type(context, next);
    while (*next)
        parameters.append(signature_type(context, next));
    return returns;
}

} // namespace cplusplus::sema

} // extern "C++"
