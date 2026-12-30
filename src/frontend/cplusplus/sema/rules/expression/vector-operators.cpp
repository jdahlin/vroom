/*
 * vector-operators.cpp: [ext:gnu_vector_size], [ext:clang_ext_vector_type]
 * the built-in operators on vectors (GCC manual, "Using Vector Instructions
 * through Built-in Functions": "The operations behave like C++ valarrays.
 * Addition is defined as the addition of the corresponding elements of the
 * operands."), the lanes a subscript or a component designates, and the
 * scalars that convert to vectors.
 *
 * [impl.clang]: what an operand may be is clang's: two vectors of one type;
 * a vector_size vector and an ext_vector_type of its lanes, of the latter's
 * type; two vectors of one size, the right one's bytes taken as the left
 * one's type (clang's -flax-vector-conversions=all) but for two
 * ext_vector_types; and a vector and a scalar, which every lane gets.
 */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;
import :context;
import :rules_conversion;
import :rules_initialization;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

enum class LaneRule : uint8_t { Arithmetic, Integral, Shift, Compare };

LaneRule lane_rule(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Multiply:
    case BinaryOperator::Divide:
    case BinaryOperator::Add:
    case BinaryOperator::Subtract:
        return LaneRule::Arithmetic;
    case BinaryOperator::Remainder:
    case BinaryOperator::BitAnd:
    case BinaryOperator::BitXor:
    case BinaryOperator::BitOr:
        return LaneRule::Integral;
    case BinaryOperator::ShiftLeft:
    case BinaryOperator::ShiftRight:
        return LaneRule::Shift;
    default:
        return LaneRule::Compare;
    }
}

bool same_lanes(VectorType a, VectorType b)
{
    return a.element() == b.element() && a.lanes() == b.lanes();
}

/* the bits of a floating-point type's significand */
unsigned significand(FundamentalType type)
{
    if (type == FundamentalType::Float)
        return 24;
    if (type == FundamentalType::Float16)
        return 11;
    if (type == FundamentalType::Bfloat16)
        return 8;
    return 53;
}

/* [impl.clang]: whether a value of the integral type `from`, no constant,
   may not be one of `to`: by the types' order, in which the unsigned one of
   two of a rank is the greater */
bool integral_loses(const Context &context, FundamentalType from,
                    FundamentalType to)
{
    unsigned a = integer_rank(from);
    unsigned b = integer_rank(to);
    if (a != b)
        return a > b;
    return !context.is_signed(from) && context.is_signed(to);
}

/* ... of the constant `value`: the bits it needs, against the element's */
bool constant_loses(const Context &context, ConstantValue held,
                    FundamentalType from, FundamentalType to)
{
    bool from_signed = context.is_signed(from);
    uint64_t value = held.low;
    /* (a 128-bit one must first be a value of 64 bits) */
    uint64_t extension = 0;
    if (from_signed && static_cast<int64_t>(value) < 0)
        extension = ~uint64_t{0};
    if (context.width(from) > 64 && held.high != extension)
        return true;
    unsigned needed = 64 - static_cast<unsigned>(std::countl_zero(value));
    if (from_signed && static_cast<int64_t>(value) < 0)
        needed = 65 - static_cast<unsigned>(std::countl_one(value));
    if (needed <= context.width(to))
        return false;
    return integral_loses(context, from, to) ||
           from_signed != context.is_signed(to);
}

} // namespace

Type ExpressionRules::vector_mask(VectorType vector)
{
    if (is_bool_vector(vector))
        return vector.type();
    FundamentalType lane = FundamentalType::Int;
    switch (context.layout(vector.element())->size) {
    case 1:
        lane = FundamentalType::Char;
        break;
    case 2:
        lane = FundamentalType::ShortInt;
        break;
    case 8:
        lane = FundamentalType::LongLongInt;
        if (vector.is_extended() &&
            context.width(FundamentalType::LongInt) == 64)
            lane = FundamentalType::LongInt;
        break;
    case 16:
        lane = FundamentalType::Int128;
        break;
    default:
        break;
    }
    return context.vector_of(Type::fundamental(lane), vector.lanes(),
                             vector.is_extended());
}

Expression ExpressionRules::vector_zero(Location at, VectorType vector)
{
    Type element = vector.element();
    LiteralCategory category = LiteralCategory::Integer;
    if (element.is_floating_point())
        category = LiteralCategory::Floating;
    Expression zero = new (context) LiteralExpression(at, element, 0, category);
    return new (context)
        ConversionExpression(zero, vector.type(), ConversionKind::VectorSplat);
}

Checked ExpressionRules::vector_lanes_known(Location at, VectorType vector)
{
    Type element = vector.element();
    if (element.is_enumeration())
        return context.not_yet(at, "ext:clang_ext_vector_type",
                               "an operation on a vector of an enumeration");
    if (element.is_floating_point() || element.is_integral())
        return done;
    return context.not_yet(at, "ext:gnu_vector_size",
                           "an operation on a vector of this element type");
}

/* [temp.dep.constexpr]: whether the value of `scalar`, the instantiation's,
   decides if a lane of `element` type holds it ([impl.clang]: an integer
   converted to a floating-point type is judged by its type) */
static bool may_fit(Expression scalar, Type element)
{
    return scalar.is_value_dependent() &&
           scalar.type().is_floating_point() == element.is_floating_point();
}

/* ... of an operand of a vector operator: the operator is made at
   instantiation */
static bool depends_on_fit(Expression operand, VectorType vector)
{
    Type type = operand.type().unqualified();
    return type.is_arithmetic() && !(type == vector.element()) &&
           !vector.is_extended() && may_fit(operand, vector.element());
}

/* the scalar operand of a vector operator, converted to the element type
   and in every lane of `vector`; [impl.clang]: an operand of a vector_size
   vector shall lose nothing (clang: "as implicit conversion would cause
   truncation"), a shift's count and an extended vector's operand may, of
   which only an integer takes no floating-point value */
Analysed<Expression> ExpressionRules::vector_operand(Location at,
                                                     Expression scalar,
                                                     VectorType vector,
                                                     bool may_lose)
{
    Type from = scalar.type().unqualified();
    Type element = vector.element();
    if (from.is_enumeration() && !from.is_scoped_enumeration()) {
        /* [impl.clang]: an unscoped enumeration's is no scalar of the lanes'
           but as a shift's count (clang has a FIXME for it) */
        if (may_lose) {
            scalar = ConversionRules(context).promote_enumeration(scalar);
            from = scalar.type().unqualified();
        } else if (context.layout(from)->size ==
                   context.layout(vector.type())->size) {
            return context.not_yet(at, "ext:gnu_vector_size",
                                   "a vector operator on an enumeration's "
                                   "value of the vector's size");
        } else if (vector.is_extended()) {
            return context.ill_formed(at, "ext:clang_ext_vector_type",
                                      "cannot convert between vector values of "
                                      "different size ('{}' and '{}')",
                                      vector.type(), from);
        } else {
            return context.ill_formed(at, "ext:gnu_vector_size",
                                      "cannot convert between scalar type '{}' "
                                      "and vector type '{}' as implicit "
                                      "conversion would cause truncation",
                                      from, vector.type());
        }
    }
    if (from.is_scoped_enumeration() || !from.is_arithmetic() ||
        (element.is_integral() && from.is_floating_point()))
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "cannot convert between vector and "
                                  "non-scalar values ('{}' and '{}')",
                                  vector.type(), scalar.type());
    bool loses = false;
    if (is_bool_vector(vector)) {
        /* (clang keeps an integer's lowest bit) */
        if (from.fundamental_type() != FundamentalType::Bool)
            return context.not_yet(at, "ext:clang_ext_vector_type",
                                   "a vector of bool and an integer");
    } else if (!(from == element) && !may_lose && !vector.is_extended() &&
               !may_fit(scalar, element)) {
        FundamentalType a = from.representation();
        FundamentalType b = element.representation();
        auto known = ConstantExpressionRules(context).evaluate(
            scalar, ConstantExpressionRules::Report::Nothing);
        if (!known)
            return known.failure();
        if (*known && from.is_integral() && element.is_integral()) {
            loses = constant_loses(context, **known, a, b);
        } else if (from.is_integral() && element.is_integral()) {
            loses = integral_loses(context, a, b);
        } else if (*known) {
            /* (exactly the value: converted back it is the same) */
            ConstantValue there = context.converted_value(**known, a, b).value;
            loses = !(there == **known);
            if (from.is_integral())
                loses =
                    !(context.converted_value(there, b, a).value == **known);
        } else if (from.is_integral()) {
            loses = context.width(a) > significand(b);
        } else {
            loses = significand(a) > significand(b);
        }
    }
    if (loses)
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "cannot convert between scalar type '{}' "
                                  "and vector type '{}' as implicit "
                                  "conversion would cause truncation",
                                  from, vector.type());
    auto converted = ConversionRules(context).arithmetic(scalar, element);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.not_yet(at, "ext:gnu_vector_size",
                               "a vector operator on a scalar of this type");
    return new (context) ConversionExpression(**converted, vector.type(),
                                              ConversionKind::VectorSplat);
}

/* two prvalues, one of vector type at least, brought to one vector type;
   none when they are vectors that have no common one */
Analysed<Optional<VectorType>>
ExpressionRules::vector_operands(Location at, Expression &left,
                                 Expression &right)
{
    auto x = left.type().unqualified().as_vector();
    auto y = right.type().unqualified().as_vector();
    if (!x) {
        auto splat = vector_operand(at, left, *y, false);
        if (!splat)
            return splat.failure();
        left = *splat;
        return y;
    }
    if (!y) {
        auto splat = vector_operand(at, right, *x, false);
        if (!splat)
            return splat.failure();
        right = *splat;
        return x;
    }
    if (x->type() == y->type())
        return x;
    if (same_lanes(*x, *y) && y->is_extended()) {
        left = new (context)
            ConversionExpression(left, y->type(), ConversionKind::VectorBits);
        return y;
    }
    if (!context.vector_bits_convert(x->type(), y->type()))
        return Optional<VectorType>();
    right = new (context)
        ConversionExpression(right, x->type(), ConversionKind::VectorBits);
    return x;
}

Analysed<Expression> ExpressionRules::vector_binary(Location at,
                                                    BinaryOperator op,
                                                    Expression left,
                                                    Expression right)
{
    if (op == BinaryOperator::ThreeWay)
        return context.ill_formed(at, "expr.spaceship",
                                  "three-way comparison between vectors is "
                                  "not supported");
    LaneRule rule = lane_rule(op);
    if (rule == LaneRule::Shift)
        return vector_shift(at, op, left, right);
    Expression a = left;
    Expression b = right;
    auto common = vector_operands(at, a, b);
    if (!common)
        return common.failure();
    if (!*common)
        return invalid_operands(at, left, right);
    VectorType vector = **common;
    if (Checked known = vector_lanes_known(at, vector); !known)
        return known.failure();
    bool integral = vector.element().is_integral();
    if ((rule == LaneRule::Integral && !integral) ||
        (is_bool_vector(vector) &&
         (rule == LaneRule::Arithmetic || op == BinaryOperator::Remainder)))
        return invalid_operands(at, left, right);
    Type result = vector.type();
    if (rule == LaneRule::Compare)
        result = vector_mask(vector);
    if (depends_on_fit(left, vector) || depends_on_fit(right, vector)) {
        std::array operands = {left, right};
        return made_dependent(
            at, DependentForm::Binary, static_cast<uint8_t>(op),
            CheckedSpan<const Expression>(operands.data(), operands.size()),
            result);
    }
    return new (context) BinaryExpression(at, op, a, b, result);
}

/* a shift: "the type of the result is that of the left operand", of whose
   lanes each is shifted by the same lane of the right one, or by a scalar */
Analysed<Expression> ExpressionRules::vector_shift(Location at,
                                                   BinaryOperator op,
                                                   Expression left,
                                                   Expression right)
{
    auto x = left.type().unqualified().as_vector();
    auto y = right.type().unqualified().as_vector();
    for (Expression operand : {left, right}) {
        Type lane = operand.type().unqualified();
        if (auto vector = lane.as_vector()) {
            if (Checked known = vector_lanes_known(at, *vector); !known)
                return known.failure();
            lane = vector->element();
            if (is_bool_vector(*vector))
                return invalid_operands(at, left, right);
        }
        if (lane.is_floating_point() || lane.is_scoped_enumeration())
            return context.ill_formed(at, "ext:gnu_vector_size",
                                      "used type '{}' where integer is "
                                      "required",
                                      operand.type());
    }
    /* [impl.clang]: a scalar shifted by a vector is converted to its lanes'
       type, and is of an ext_vector_type whatever the vector's is */
    if (!x) {
        Type result = context.vector_of(y->element(), y->lanes(), true);
        auto splat = vector_operand(at, left, *result.as_vector(), true);
        if (!splat)
            return splat.failure();
        return new (context) BinaryExpression(at, op, *splat, right, result);
    }
    if (!y) {
        auto splat = vector_operand(at, right, *x, true);
        if (!splat)
            return splat.failure();
        return new (context) BinaryExpression(at, op, left, *splat, x->type());
    }
    if (x->lanes() != y->lanes())
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "vector operands do not have the same "
                                  "number of elements ('{}' and '{}')",
                                  left.type(), right.type());
    if (context.layout(x->element())->size !=
        context.layout(y->element())->size)
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "vector operands do not have the same "
                                  "elements sizes ('{}' and '{}')",
                                  left.type(), right.type());
    return new (context) BinaryExpression(at, op, left, right, x->type());
}

/* the unary +, - and ~ "of the corresponding elements"; [impl.clang]: ! is
   the comparison of each lane with 0 */
Analysed<Expression>
ExpressionRules::vector_unary(Location at, UnaryOperator op, Expression operand)
{
    VectorType vector = *operand.type().unqualified().as_vector();
    if (Checked known = vector_lanes_known(at, vector); !known)
        return known.failure();
    /* ([impl.clang]: ! of <arm_neon.h>'s is none) */
    if (op == UnaryOperator::Not && vector.is_neon())
        return invalid_argument(at, operand);
    if (op == UnaryOperator::Not)
        return new (context)
            BinaryExpression(at, BinaryOperator::Equal, operand,
                             vector_zero(at, vector), vector_mask(vector));
    if (op == UnaryOperator::Complement && !vector.element().is_integral())
        return invalid_argument(at, operand);
    if (is_bool_vector(vector))
        return context.not_yet(at, "ext:clang_ext_vector_type",
                               "a unary operator on a vector of bool");
    return new (context) UnaryExpression(at, op, operand, vector.type());
}

/* [impl.clang]: && and || of vectors evaluate both operands: each lane
   compared with 0, the masks combined */
Analysed<Expression> ExpressionRules::vector_logical(Location at, bool and_,
                                                     Expression left,
                                                     Expression right)
{
    Expression a = left;
    Expression b = right;
    auto common = vector_operands(at, a, b);
    if (!common)
        return common.failure();
    if (!*common)
        return invalid_operands(at, left, right);
    VectorType vector = **common;
    if (Checked known = vector_lanes_known(at, vector); !known)
        return known.failure();
    if (is_bool_vector(vector))
        return invalid_operands(at, left, right);
    Type mask = vector_mask(vector);
    if (depends_on_fit(left, vector) || depends_on_fit(right, vector)) {
        std::array operands = {left, right};
        return made_dependent(
            at, DependentForm::Logical, static_cast<uint8_t>(and_),
            CheckedSpan<const Expression>(operands.data(), operands.size()),
            mask);
    }
    Expression zero = vector_zero(at, vector);
    Expression l = new (context)
        BinaryExpression(at, BinaryOperator::NotEqual, a, zero, mask);
    Expression r = new (context)
        BinaryExpression(at, BinaryOperator::NotEqual, b, zero, mask);
    BinaryOperator combined = BinaryOperator::BitOr;
    if (and_)
        combined = BinaryOperator::BitAnd;
    Expression lanes = new (context) BinaryExpression(at, combined, l, r, mask);
    return new (context)
        VectorOperationNode(at, VectorOperator::Logical, mask,
                            CheckedSpan<const Expression>(&lanes, 1));
}

/* [impl.clang]: c ? a : b of a vector of integers c: each lane of a where
   c's is not 0, else b's; a and b of one vector type, or one a scalar that
   fits it, or both scalars, whose common type makes a vector like c */
Analysed<Expression> ExpressionRules::vector_conditional(Location at,
                                                         Expression condition,
                                                         Expression if_true,
                                                         Expression if_false)
{
    VectorType chosen = *condition.type().unqualified().as_vector();
    if (Checked known = vector_lanes_known(at, chosen); !known)
        return known.failure();
    std::array values = {condition, if_true, if_false};
    for (Expression &operand : values) {
        auto value = InitializationRules(context).pointer_value(operand);
        if (!value)
            return value.failure();
        operand = *value;
    }
    Expression a = values[1];
    Expression b = values[2];
    Type x = a.type().unqualified();
    Type y = b.type().unqualified();
    Optional<VectorType> vector = x.as_vector();
    if (!vector)
        vector = y.as_vector();
    if (vector && x.as_vector() && y.as_vector() && !(x == y))
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "vector operands to the vector conditional "
                                  "must be the same type ('{}' and '{}')",
                                  if_true.type(), if_false.type());
    if (vector) {
        if (auto common = vector_operands(at, a, b); !common)
            return common.failure();
    } else {
        if (!x.is_arithmetic() || !y.is_arithmetic())
            return context.not_yet(at, "ext:gnu_vector_size",
                                   "a vector conditional of these operands");
        Type common = x;
        if (!(x == y)) {
            auto usual = ConversionRules(context).usual_arithmetic(a, b);
            if (!usual)
                return usual.failure();
            common = *usual;
        }
        vector = context.vector_of(common, chosen.lanes(), chosen.is_extended())
                     .as_vector();
        a = new (context) ConversionExpression(a, vector->type(),
                                               ConversionKind::VectorSplat);
        b = new (context) ConversionExpression(b, vector->type(),
                                               ConversionKind::VectorSplat);
    }
    if (Checked known = vector_lanes_known(at, *vector); !known)
        return known.failure();
    if (vector->is_extended() != chosen.is_extended())
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "cannot mix vectors and extended vectors in "
                                  "a vector conditional");
    if (vector->lanes() != chosen.lanes())
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "vector condition type '{}' and result type "
                                  "'{}' do not have the same number of "
                                  "elements",
                                  condition.type(), vector->type());
    if (is_bool_vector(chosen) != is_bool_vector(*vector))
        return context.not_yet(at, "ext:clang_ext_vector_type",
                               "a conditional of a vector of bool");
    if (context.layout(chosen.element())->size !=
        context.layout(vector->element())->size)
        return context.ill_formed(at, "ext:gnu_vector_size",
                                  "vector condition type '{}' and result type "
                                  "'{}' do not have elements of the same size",
                                  condition.type(), vector->type());
    std::array operands = {values[0], a, b};
    return new (context) VectorOperationNode(
        at, VectorOperator::Select, vector->type(),
        CheckedSpan<const Expression>(operands.data(), operands.size()));
}

/* v[i]: "Vectors can be subscripted as if the vector were an array with the
   same number of elements and base type."  [impl.clang]: an lvalue of an
   lvalue, else an xvalue */
Analysed<Expression> ExpressionRules::vector_element(Location at,
                                                     Expression vector,
                                                     Expression index)
{
    auto value = InitializationRules(context).pointer_value(index);
    if (!value)
        return value.failure();
    Expression lane = ConversionRules(context).promote_enumeration(*value);
    if (!lane.type().is_integral())
        return context.ill_formed(at, "expr.sub",
                                  "array subscript is not an integer");
    if (vector.is_prvalue())
        vector = new (context) Materialize(vector);
    Type element = vector.type().unqualified().as_vector()->element();
    return new (context) VectorElementNode(
        at, vector, lane, element.qualified(vector.type().qualifiers()));
}

/* the lane a letter names, of the set (xyzw or rgba) the first one is of */
static Optional<uint32_t> component_lane(std::string_view set, char letter)
{
    size_t lane = set.find(letter);
    if (lane == std::string_view::npos)
        return none_value;
    return static_cast<uint32_t>(lane);
}

/* [ext:clang_ext_vector_type]: v.name: the lanes named by x, y, z, w or
   r, g, b, a, by s and hexadecimal digits, or by hi, lo, even and odd: one
   an lvalue of its element, several a vector of them ([impl.clang]: an
   lvalue too, whose assignment is refused: VectorOperator::Swizzle) */
Analysed<Expression>
ExpressionRules::vector_component(Location at, Expression object, Name name)
{
    VectorType vector = *object.type().unqualified().as_vector();
    size_t length = 0;
    const char *spelled = context.spelling(name, &length);
    std::string_view text(spelled, length);
    ScratchFrame<uint32_t> named(context.scratch);
    uint32_t lanes = vector.lanes();
    bool halves =
        text == "hi" || text == "lo" || text == "even" || text == "odd";
    if (halves) {
        if (lanes % 2)
            return context.not_yet(at, "ext:clang_ext_vector_type",
                                   "half of a vector of an odd number of "
                                   "lanes");
        for (uint32_t i = 0; i < lanes / 2; i++) {
            uint32_t lane = i;
            if (text == "hi")
                lane = lanes / 2 + i;
            else if (text != "lo")
                lane = i * 2 + static_cast<uint32_t>(text == "odd");
            named.append(lane);
        }
    } else if (text.size() > 1 && (text[0] == 's' || text[0] == 'S')) {
        std::string_view digits = text;
        digits.remove_prefix(1);
        for (char digit : digits) {
            auto lane = component_lane("0123456789abcdef", digit);
            if (!lane)
                lane = component_lane("0123456789ABCDEF", digit);
            if (!lane)
                return illegal_component(at, name);
            named.append(*lane);
        }
    } else {
        std::string_view set = "xyzw";
        if (!component_lane(set, text[0]))
            set = "rgba";
        for (char letter : text) {
            auto lane = component_lane(set, letter);
            if (!lane)
                return illegal_component(at, name);
            named.append(*lane);
        }
    }
    for (uint32_t lane : named)
        if (lane >= lanes)
            return context.ill_formed(at, "ext:clang_ext_vector_type",
                                      "vector component access exceeds type "
                                      "'{}'",
                                      object.type());
    Type index = Type::fundamental(FundamentalType::Int);
    if (named.size() == 1) {
        Expression lane = new (context)
            LiteralExpression(at, index, named[0], LiteralCategory::Integer);
        return vector_element(at, object, lane);
    }
    if (named.size() != 2 && named.size() != 3 && named.size() != 4 &&
        named.size() != 8 && named.size() != 16)
        return context.not_yet(at, "ext:clang_ext_vector_type",
                               "this number of vector components");
    auto value = InitializationRules(context).pointer_value(object);
    if (!value)
        return value.failure();
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(*value);
    for (uint32_t lane : named)
        operands.append(new (context) LiteralExpression(
            at, index, lane, LiteralCategory::Integer));
    return new (context) VectorOperationNode(
        at, VectorOperator::Swizzle,
        context.vector_of(vector.element(), named.size(), true),
        operands.span());
}

Failed ExpressionRules::illegal_component(Location at, Name name)
{
    return context.ill_formed(at, "ext:clang_ext_vector_type",
                              "illegal vector component name '{}'", name);
}

} // namespace cplusplus::sema

} // extern "C++"
