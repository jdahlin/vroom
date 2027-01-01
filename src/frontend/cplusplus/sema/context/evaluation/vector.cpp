/*
 * vector.cpp: [ext:gnu_vector_size], [ext:clang_ext_vector_type] vectors in
 * constant evaluation (evaluator.h).  A vector's value is the address of an
 * object of the evaluation, as a class's is; an operator works on the lanes.
 */
module;

#include <array>
#include <math.h>
#include <stdint.h>
#include "common/big-integer.h"
#include "common/softfloat.h"

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [ext:gnu_vector_size]: a vector's lanes are packed bits (a bool vector's), or
   elements in order */
Evaluated Evaluator::lane(Expression at, ConstantAddress vector,
                          VectorType type, uint32_t i)
{
    if (is_bool_vector(type)) {
        Evaluated byte = load_scalar(
            at, vector.moved(i / 8),
            Type::fundamental(FundamentalType::UnsignedChar), none_value);
        if (!byte)
            return byte;
        return value(byte.value >> (i % 8) & 1);
    }
    auto size = static_cast<uint32_t>(context.layout(type.element())->size);
    return load_scalar(at, vector.moved(i * size), type.element(), none_value);
}

/* [ext:gnu_vector_size] */
bool Evaluator::store_lane(Expression at, ConstantAddress vector,
                           VectorType type, uint32_t i, ConstantValue stored)
{
    if (is_bool_vector(type)) {
        Type byte = Type::fundamental(FundamentalType::UnsignedChar);
        uint64_t before = 0;
        if (i % 8) {
            Evaluated held =
                load_scalar(at, vector.moved(i / 8), byte, none_value);
            if (!held)
                return false;
            before = held.value;
        }
        return store(at, vector.moved(i / 8), byte,
                     ConstantValue::of(before | (stored.low & 1) << (i % 8)));
    }
    auto size = static_cast<uint32_t>(context.layout(type.element())->size);
    return store(at, vector.moved(i * size), type.element(), stored);
}

/* [ext:gnu_vector_size], [ext:gnu_complex]: the vector or complex prvalue
   `e` as an object: its address */
Evaluated Evaluator::object_value(Expression e)
{
    if (folding())
        return violated(Violation::None, e);
    if (e.kind() == ExpressionKind::Assigned && assigning)
        return valued(assigning->before);
    Evaluated object = make(e.where(), e.type());
    if (!object || !initialize(object.address(), e.type(), e))
        return {};
    return object;
}

/* [ext:gnu_vector_size]: the vector object at `place` given a value only
   vectors have: false, and no failure, when `made` says `e` is another */
bool Evaluator::vector_lanes(ConstantAddress place, VectorType type,
                             Expression e, bool &made)
{
    made = true;
    if (assigning && assigning->operand == e)
        return copy(place, ConstantAddress::from_value(assigning->right.low),
                    type.type(), e);
    switch (e.kind()) {
    case ExpressionKind::Assigned:
        return assigning &&
               copy(place, ConstantAddress::from_value(assigning->before.low),
                    type.type(), e);
    case ExpressionKind::Aggregate: {
        if (!zero_initialize(place, type.type(), e))
            return false;
        uint32_t i = 0;
        for (Expression given : e.arguments()) {
            Evaluated made_ = prvalue(given);
            if (!made_ ||
                !store_lane(e, place, type, i++, held(made_, given.type())))
                return false;
        }
        return true;
    }
    case ExpressionKind::Unary:
        return vector_unary(place, type, e);
    case ExpressionKind::Binary:
        return vector_binary(place, type, e);
    case ExpressionKind::VectorOperation:
        return vector_operation(place, type, e);
    case ExpressionKind::Conversion:
        return vector_conversion(place, type, e);
    default:
        made = false;
        return false;
    }
}

/* [ext:gnu_vector_size] */
bool Evaluator::vector_conversion(ConstantAddress place, VectorType type,
                                  Expression e)
{
    Expression operand = e.operand();
    if (e.conversion() == ConversionKind::VectorSplat) {
        Evaluated scalar = prvalue(operand);
        ConstantValue splat = held(scalar, operand.type());
        for (uint32_t i = 0; scalar && i < type.lanes(); i++)
            if (!store_lane(e, place, type, i, splat))
                return false;
        return scalar.known;
    }
    /* ([impl.clang]: the bytes of an integer are no constant expression) */
    if (!operand.type().as_vector())
        return static_cast<bool>(violated(Violation::None, e));
    Evaluated from = prvalue(operand);
    return from && copy(place, from.address(), type.type(), e);
}

/* [ext:gnu_vector_size] */
bool Evaluator::vector_unary(ConstantAddress place, VectorType type,
                             Expression e)
{
    VectorType from = *e.operand().type().as_vector();
    Evaluated operand = prvalue(e.operand());
    if (!operand)
        return false;
    FundamentalType element = from.element().representation();
    for (uint32_t i = 0; i < type.lanes(); i++) {
        Evaluated x = lane(e, operand.address(), from, i);
        if (!x)
            return false;
        ConstantValue of_x = held(x, from.element());
        ConstantValue made;
        if (e.unary_operator() == UnaryOperator::Not) {
            Evaluated is =
                operated(e,
                         context.binary_value(BinaryOperator::Equal, of_x,
                                              element, {}, element),
                         {});
            if (!is)
                return false;
            made.low = made.high = uint64_t{0} - is.value;
        } else if (e.unary_operator() == UnaryOperator::Minus &&
                   from.element().is_integral()) {
            /* ([impl.clang]: the least value's negative wraps) */
            if (has_two_words(element))
                made = ConstantValue::of_bits(0 - of_x.bits());
            else
                made.low =
                    context.integral_value(uint64_t{0} - x.value, element);
        } else {
            Evaluated of = operated(
                e, context.unary_value(e.unary_operator(), of_x, element), {});
            if (!of)
                return false;
            made = held(of, type.element());
        }
        if (!store_lane(e, place, type, i, made))
            return false;
    }
    return true;
}

/* [ext:gnu_vector_size] */
bool Evaluator::vector_binary(ConstantAddress place, VectorType type,
                              Expression e)
{
    auto of_left = e.left().type().as_vector();
    auto of_right = e.right().type().as_vector();
    if (!of_left || !of_right)
        return static_cast<bool>(unsupported(e, "this operator on vectors"));
    Evaluated left = prvalue(e.left());
    if (!left)
        return false;
    Evaluated right = prvalue(e.right());
    if (!right)
        return false;
    bool compares = static_cast<bool>(comparison(e.binary_operator()));
    for (uint32_t i = 0; i < type.lanes(); i++) {
        Evaluated x = lane(e, left.address(), *of_left, i);
        if (!x)
            return false;
        ConstantValue of_x = held(x, of_left->element());
        Evaluated y = lane(e, right.address(), *of_right, i);
        if (!y)
            return false;
        ConstantValue of_y = held(y, of_right->element());
        Evaluated made = operated(
            e,
            context.binary_value(e.binary_operator(), of_x,
                                 of_left->element().representation(), of_y,
                                 of_right->element().representation()),
            of_y);
        if (!made)
            return false;
        /* ("a vector of 0 when a comparison is false, and -1 when it is
           true") */
        ConstantValue stored = held(made, type.element());
        if (compares)
            stored.low = stored.high = uint64_t{0} - made.value;
        if (!store_lane(e, place, type, i, stored))
            return false;
    }
    return true;
}

/* [ext:clang_builtin_functions]: one lane of an elementwise builtin of
   integers; none: it has no value here */
Optional<uint64_t> Evaluator::elementwise(VectorOperator op, Type element,
                                          uint64_t x, uint64_t y,
                                          uint64_t z) const
{
    FundamentalType which = element.representation();
    unsigned width = context.width(which);
    bool is_signed = context.is_signed(which);
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    uint64_t bits = x & mask;
    uint64_t made = 0;
    bool less = x < y;
    if (is_signed)
        less = static_cast<int64_t>(x) < static_cast<int64_t>(y);
    switch (op) {
    case VectorOperator::Minimum:
    case VectorOperator::ReduceMinimum:
        if (less)
            return x;
        return y;
    case VectorOperator::Maximum:
    case VectorOperator::ReduceMaximum:
        if (less)
            return y;
        return x;
    case VectorOperator::ReduceAnd:
        return x & y;
    case VectorOperator::ReduceOr:
        return x | y;
    case VectorOperator::ReduceXor:
        return x ^ y;
    case VectorOperator::Absolute:
        if (!is_signed || static_cast<int64_t>(x) >= 0)
            return x;
        made = uint64_t{0} - x;
        if (context.integral_value(made, which) == x)
            return none_value;
        return made;
    case VectorOperator::AddSaturated:
    case VectorOperator::SubtractSaturated: {
        BinaryOperator of = BinaryOperator::Add;
        if (op == VectorOperator::SubtractSaturated)
            of = BinaryOperator::Subtract;
        uint64_t highest = mask;
        uint64_t lowest = 0;
        if (is_signed) {
            highest = mask >> 1;
            lowest = ~highest;
        }
        if (is_signed) {
            OperationValue sum = context.binary_value(
                of, ConstantValue::of(x), which, ConstantValue::of(y), which);
            if (sum.fault == OperationFault::None)
                return sum.value.low;
            /* (it passes the end the second operand moves towards) */
            bool negative = static_cast<int64_t>(y) < 0;
            if (negative == (of == BinaryOperator::Add))
                return lowest;
            return highest;
        }
        if (of == BinaryOperator::Add) {
            if (y > highest - x)
                return highest;
            return x + y;
        }
        if (less)
            return lowest;
        return x - y;
    }
    /* (the scalar builtins' operations; the zeros of zero: no value) */
    case VectorOperator::PopulationCount:
    case VectorOperator::BitReverse:
    case VectorOperator::LeadingZeros:
    case VectorOperator::TrailingZeros: {
        frontend::VfoldOp of = frontend::VfoldOp::Popcount;
        if (op == VectorOperator::BitReverse)
            of = frontend::VfoldOp::Bitreverse;
        else if (op == VectorOperator::LeadingZeros)
            of = frontend::VfoldOp::Clz;
        else if (op == VectorOperator::TrailingZeros)
            of = frontend::VfoldOp::Ctz;
        common::UInt128 counted = 0;
        if (!frontend::vfold_integer(of, bits, width, &counted))
            return none_value;
        return context.integral_value(static_cast<uint64_t>(counted), which);
    }
    /* "z is taken modulo the bit width" */
    case VectorOperator::FunnelLeft:
    case VectorOperator::FunnelRight: {
        auto by = static_cast<unsigned>((z & mask) % width);
        uint64_t low = y & mask;
        if (op == VectorOperator::FunnelRight) {
            made = low;
            if (by)
                made = low >> by | bits << (width - by);
        } else {
            made = bits;
            if (by)
                made = bits << by | low >> (width - by);
        }
        return context.integral_value(made & mask, which);
    }
    default:
        return none_value;
    }
}

/* [ext:clang_builtin_functions]: __builtin_elementwise_abs of a
   floating-point value, and _fma of floats and of doubles */
Evaluated Evaluator::elementwise_floating(Expression at, Type element,
                                          uint64_t x, uint64_t y, uint64_t z)
{
    const FundamentalType which = element.representation();
    const bool fused =
        at.vector_operator() == VectorOperator::MultiplyAdd &&
        (which == FundamentalType::Float || which == FundamentalType::Double);
    if (at.vector_operator() != VectorOperator::Absolute && !fused)
        return unsupported(at, "this elementwise builtin");
    std::array<common::UInt128, 3> given{};
    uint32_t count = 0;
    for (uint64_t operand : {x, y, z})
        given[count++] =
            context.binary128_of(ConstantValue::of(operand), which);
    if (!fused)
        return valued(context.floating_value(
            given[0] & ~(common::UInt128{1} << 127), which));
    double made = 0;
    if (which == FundamentalType::Float)
        made = fmaf(common::softfloat_to_float(given[0]),
                    common::softfloat_to_float(given[1]),
                    common::softfloat_to_float(given[2]));
    else
        made = fma(common::softfloat_to_double(given[0]),
                   common::softfloat_to_double(given[1]),
                   common::softfloat_to_double(given[2]));
    return valued(
        context.floating_value(common::softfloat_of_double(made), which));
}

/* the value of a lane operation of type `element`: `at` has none when it is
   not computed here */
Evaluated Evaluator::elementwise(Expression at, Type element, uint64_t x,
                                 uint64_t y, uint64_t z)
{
    VectorOperator op = at.vector_operator();
    if (op == VectorOperator::ReduceAdd ||
        op == VectorOperator::ReduceMultiply) {
        BinaryOperator of = BinaryOperator::Add;
        if (op == VectorOperator::ReduceMultiply)
            of = BinaryOperator::Multiply;
        FundamentalType which = element.representation();
        return operated(at,
                        context.binary_value(of, ConstantValue::of(x), which,
                                             ConstantValue::of(y), which),
                        ConstantValue::of(y));
    }
    if (element.is_floating_point() &&
        !is_held_in_object(element.representation()))
        return elementwise_floating(at, element, x, y, z);
    if (!element.is_integral() || is_held_in_object(element.representation()))
        return unsupported(at, "this elementwise builtin");
    if (auto made = elementwise(op, element, x, y, z))
        return value(*made);
    return violated(Violation::None, at);
}

/* [ext:clang_builtin_functions]: __builtin_elementwise_add_sat, _sub_sat, _min,
   _max or _abs of integers of more than 64 bits */
Evaluated Evaluator::elementwise_wide(Expression at, Type type,
                                      ConstantValue left, ConstantValue right)
{
    VectorOperator op = at.vector_operator();
    FundamentalType which = type.representation();
    unsigned width = context.width(which);
    bool is_signed = context.is_signed(which);
    common::BigInteger x = context.big_integer_of(left, which);
    if (op == VectorOperator::Absolute) {
        if (x.is_negative())
            x = x.negated();
        if (!x.fits(width, is_signed))
            return violated(Violation::None, at);
        return valued(context.kept_big_integer(x, which));
    }
    common::BigInteger y = context.big_integer_of(right, which);
    common::BigInteger made;
    BinaryOperator reduces = BinaryOperator::Add;
    switch (op) {
    case VectorOperator::Minimum:
    case VectorOperator::ReduceMinimum:
        if (x.compare(y) < 0)
            return valued(left);
        return valued(right);
    case VectorOperator::Maximum:
    case VectorOperator::ReduceMaximum:
        if (x.compare(y) < 0)
            return valued(right);
        return valued(left);
    case VectorOperator::ReduceMultiply:
        reduces = BinaryOperator::Multiply;
        [[fallthrough]];
    case VectorOperator::ReduceAdd:
        return operated(
            at, context.binary_value(reduces, left, which, right, which),
            right);
    case VectorOperator::ReduceAnd:
    case VectorOperator::ReduceOr:
    case VectorOperator::ReduceXor:
        reduces = BinaryOperator::BitAnd;
        if (op == VectorOperator::ReduceOr)
            reduces = BinaryOperator::BitOr;
        else if (op == VectorOperator::ReduceXor)
            reduces = BinaryOperator::BitXor;
        return valued(context.kept_big_integer(
            x.operate(integer_operation(reduces), y), which));
    default:
        break;
    }
    if (op == VectorOperator::AddSaturated)
        made = x.plus(y);
    else if (op == VectorOperator::SubtractSaturated)
        made = x.minus(y);
    else
        return unsupported(at, "this elementwise builtin");
    if (!made.fits(width, is_signed)) {
        /* (the end it passes: all ones but a sign, or their complement) */
        bool below = made.is_negative();
        uint64_t ones = width;
        if (is_signed)
            ones--;
        made = common::BigInteger::power_of_two(ones).minus(
            common::BigInteger::of(1, false));
        if (below && is_signed)
            made = made.complement();
        else if (below)
            made = common::BigInteger();
    }
    return valued(context.kept_big_integer(made, which));
}

/* [ext:gnu_vector_size]: a reduction, or an elementwise builtin of scalars */
Evaluated Evaluator::vector_scalar(Expression e)
{
    if (folding())
        return violated(Violation::None, e);
    std::array<uint64_t, 3> given{};
    std::array<ConstantValue, 3> wide{};
    uint32_t count = 0;
    for (Expression operand : e.arguments()) {
        auto vector = operand.type().as_vector();
        Evaluated made = prvalue(operand);
        if (!made)
            return made;
        if (vector) {
            Evaluated folded = lane(e, made.address(), *vector, 0);
            for (uint32_t i = 1; folded && i < vector->lanes(); i++) {
                Evaluated next = lane(e, made.address(), *vector, i);
                if (!next)
                    return next;
                Type of = vector->element();
                if (of.is_integral() && is_held_in_object(of.representation()))
                    folded = elementwise_wide(e, of, held(folded, of),
                                              held(next, of));
                else
                    folded = elementwise(e, of, folded.value, next.value, 0);
            }
            return folded;
        }
        wide[count] = held(made, operand.type());
        given[count++] = made.value;
    }
    if (e.type().is_integral() && is_held_in_object(e.type().representation()))
        return elementwise_wide(e, e.type(), wide[0], wide[1]);
    /* (__builtin_elementwise_clzg's value of zero) */
    if (count == 2 && !given[0] &&
        (e.vector_operator() == VectorOperator::LeadingZeros ||
         e.vector_operator() == VectorOperator::TrailingZeros))
        return value(given[1]);
    return elementwise(e, e.type(), given[0], given[1], given[2]);
}

/* [ext:gnu_vector_size] */
bool Evaluator::vector_operation(ConstantAddress place, VectorType type,
                                 Expression e)
{
    std::array<ConstantAddress, 3> from{};
    std::array<Optional<VectorType>, 3> of{};
    uint32_t operands = 0;
    VectorOperator op = e.vector_operator();
    /* ([impl.clang]: several lanes named at once are no constant expression) */
    if (op == VectorOperator::Swizzle)
        return static_cast<bool>(violated(Violation::None, e));
    bool moves = op == VectorOperator::Shuffle;
    uint32_t to = 0;
    /* (a lane of -1 is any value: [impl.clang], no constant expression) */
    for (Expression operand : e.arguments()) {
        auto vector = operand.type().as_vector();
        if (vector && operands < 3) {
            Evaluated made = prvalue(operand);
            if (!made)
                return false;
            of[operands] = vector;
            from[operands++] = made.address();
            continue;
        }
        if (!moves || !operands)
            break;
        uint64_t index = operand.value().low;
        uint32_t side = 0;
        while (side + 1 < operands && index >= of[side]->lanes()) {
            index -= of[side]->lanes();
            side++;
        }
        if (index >= of[side]->lanes())
            return static_cast<bool>(violated(Violation::None, e));
        Evaluated x =
            lane(e, from[side], *of[side], static_cast<uint32_t>(index));
        if (!x ||
            !store_lane(e, place, type, to++, held(x, of[side]->element())))
            return false;
    }
    if (moves)
        return true;
    /* ([impl.clang]: a condition of vectors is no constant expression) */
    if (op == VectorOperator::Select || !operands)
        return static_cast<bool>(violated(Violation::None, e));
    for (uint32_t i = 0; i < type.lanes(); i++) {
        std::array<uint64_t, 3> given{};
        ConstantValue first;
        for (uint32_t k = 0; k < operands; k++) {
            Evaluated x = lane(e, from[k], *of[k], i);
            if (!x)
                return false;
            given[k] = x.value;
            if (k == 0)
                first = held(x, of[0]->element());
        }
        Evaluated made;
        if (op == VectorOperator::Logical)
            made = value(given[0] & 1);
        else if (op == VectorOperator::Convert)
            made = operated(e,
                            context.converted_value(
                                first, of[0]->element().representation(),
                                type.element().representation()),
                            first);
        else if (operands == 2 && !given[0] &&
                 (op == VectorOperator::LeadingZeros ||
                  op == VectorOperator::TrailingZeros))
            made = value(given[1]);
        else
            made = elementwise(e, type.element(), given[0], given[1], given[2]);
        if (!made || !store_lane(e, place, type, i, held(made, type.element())))
            return false;
    }
    return true;
}

/* [expr.ass] of a vector: assign(), its values objects */
Evaluated Evaluator::assign_vector(Expression e)
{
    Expression object = e.assigned_object();
    Expression operand = e.assigned_operand();
    Evaluated right = prvalue(operand);
    if (!right)
        return right;
    bool reads = static_cast<bool>(e.compound_operator());
    Evaluated place;
    if (reads)
        place = locate(object);
    else
        place = locate_assigned(object);
    if (!place)
        return place;
    if (!assignable(e, place.address()))
        return {};
    Evaluated old = value(0);
    if (reads) {
        old = make(object.where(), object.type().unqualified());
        if (!old || !copy(old.address(), place.address(), object.type(), e))
            return {};
    }
    Evaluated assigned =
        assigned_value(e, right.constant(), place.address(), old.constant());
    if (!assigned ||
        !copy(place.address(), assigned.address(), object.type(), e))
        return {};
    return place;
}

/* [ext:gnu_vector_size]: v[i]: the lane's object */
Evaluated Evaluator::locate_lane(Expression e, bool extend)
{
    VectorType type = *e.left().type().as_vector();
    Evaluated vector = locate(e.left(), extend);
    if (!vector)
        return vector;
    auto i = lane_index(e, type);
    if (!i)
        return {};
    if (is_bool_vector(type))
        return unsupported(e, "a lane of a boolean vector");
    auto size = static_cast<uint32_t>(context.layout(type.element())->size);
    return value(vector.address().moved(*i * size));
}

/* [ext:gnu_vector_size] */
Optional<uint32_t> Evaluator::lane_index(Expression e, VectorType type)
{
    Evaluated index = prvalue(e.right());
    if (!index)
        return none_value;
    if (index.value < type.lanes())
        return static_cast<uint32_t>(index.value);
    if (index.value == type.lanes())
        (void)stated(e, "read of dereferenced one-past-the-end pointer is not "
                        "allowed in a constant expression");
    else
        (void)violated(Violation::None, e);
    return none_value;
}

/* [ext:gnu_vector_size]: a lane of packed bits, read */
Evaluated Evaluator::packed_lane(Expression e)
{
    VectorType type = *e.left().type().as_vector();
    Evaluated vector = locate(e.left());
    if (!vector)
        return vector;
    auto i = lane_index(e, type);
    if (!i)
        return {};
    return lane(e, vector.address(), type, *i);
}

} // namespace cplusplus::sema

} // extern "C++"
