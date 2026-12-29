/*
 * complex.cpp: [ext:gnu_complex] complex values in constant evaluation
 * (evaluator.h).  A complex value is the address of an object of the
 * evaluation, its real part then its imaginary one.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* the address of part `i` of a complex object of parts of type `part` */
ConstantAddress Evaluator::part_at(ConstantAddress complex, Type part,
                                   uint32_t i) const
{
    auto size = static_cast<uint32_t>(context.layout(part)->size);
    return complex.moved(i * size);
}

/* the parts of an operand: of a real one, the value alone */
bool Evaluator::operand_parts(Expression at, Expression operand,
                              ComplexOperand &out)
{
    Evaluated made = prvalue(operand);
    if (!made)
        return false;
    auto complex = operand.type().as_complex();
    if (!complex) {
        out = {.type = operand.type().unqualified(),
               .real = held(made, operand.type()),
               .imag = none_value};
        return true;
    }
    Type part = complex->part().unqualified();
    Evaluated real = load_scalar(at, made.address(), part, none_value);
    if (!real)
        return false;
    ConstantValue x = held(real, part);
    Evaluated imag =
        load_scalar(at, part_at(made.address(), part, 1), part, none_value);
    if (!imag)
        return false;
    out = {.type = part, .real = x, .imag = held(imag, part)};
    return true;
}

bool Evaluator::store_parts(Expression at, ConstantAddress place, Type part,
                            ConstantValue real, ConstantValue imag)
{
    return store(at, place, part, real) &&
           store(at, part_at(place, part, 1), part, imag);
}

/* x op y of two parts */
bool Evaluator::part_operation(Expression at, BinaryOperator op, Type part,
                               ConstantValue x, ConstantValue y,
                               ConstantValue &out)
{
    FundamentalType which = part.representation();
    Evaluated made =
        operated(at, context.binary_value(op, x, which, y, which), y);
    if (!made)
        return false;
    out = held(made, part);
    return true;
}

/* +0 of a part's type */
static ConstantValue zero_of(Type part)
{
    if (has_two_words(part.representation()))
        return ConstantValue::of_bits(common::softfloat_of_double(0.0));
    return ConstantValue::of(0);
}

/* [ext:gnu_complex]: the parts of a product or a quotient in the format of
   their type, held as binary128: Annex G of C, as clang folds it
   ([impl.clang]).  No NaN or infinity on the way is an error */
class ComplexArithmetic
{
  public:
    struct Value {
        common::UInt128 real;
        common::UInt128 imag;
    };
    explicit ComplexArithmetic(common::FloatFormat format) : format(format)
    {
    }
    /* whether each operation is one of this format */
    bool folded = true;
    Value product(Value x, Value y);
    Value quotient(Value x, Value y);
    /* ... by a real value, each part's */
    Value each(common::FloatOperation op, Value x, common::UInt128 y)
    {
        return {.real = operate(op, x.real, y), .imag = operate(op, x.imag, y)};
    }

  private:
    common::FloatFormat format;
    static constexpr common::UInt128 sign = common::UInt128{1} << 127;
    static constexpr common::UInt128 infinity = common::UInt128{0x7fff} << 112;
    static constexpr int bias = 16383;

    common::UInt128 operate(common::FloatOperation op, common::UInt128 x,
                            common::UInt128 y)
    {
        common::FloatResult result = common::float_operate(
            op, format, common::FloatRounding::NearestEven, x, y);
        folded = folded && result.folded;
        return result.value;
    }
    common::UInt128 times(common::UInt128 x, common::UInt128 y)
    {
        return operate(common::FloatOperation::Multiply, x, y);
    }
    common::UInt128 plus(common::UInt128 x, common::UInt128 y)
    {
        return operate(common::FloatOperation::Add, x, y);
    }
    common::UInt128 minus(common::UInt128 x, common::UInt128 y)
    {
        return operate(common::FloatOperation::Subtract, x, y);
    }
    static bool is_infinite(Value x)
    {
        return common::softfloat_is_infinity(x.real) ||
               common::softfloat_is_infinity(x.imag);
    }
    static bool is_finite(Value x)
    {
        return (x.real & infinity) != infinity &&
               (x.imag & infinity) != infinity;
    }
    static bool is_nan(Value x)
    {
        return common::softfloat_is_nan(x.real) &&
               common::softfloat_is_nan(x.imag);
    }
    /* an infinity as 1, any other value as 0, of its sign */
    static common::UInt128 boxed(common::UInt128 x)
    {
        if (common::softfloat_is_infinity(x))
            return (x & sign) | power(0);
        return x & sign;
    }
    static Value boxed(Value x)
    {
        return {.real = boxed(x.real), .imag = boxed(x.imag)};
    }
    static common::UInt128 without_nan(common::UInt128 x)
    {
        if (common::softfloat_is_nan(x))
            return x & sign;
        return x;
    }
    static Value without_nan(Value x)
    {
        return {.real = without_nan(x.real), .imag = without_nan(x.imag)};
    }
    static common::UInt128 power(int exponent)
    {
        return static_cast<common::UInt128>(exponent + bias) << 112;
    }
    static int exponent_of(common::UInt128 x);
    common::UInt128 scaled(common::UInt128 x, int by);
};

/* the exponent of a finite `x`, zero's 0 */
int ComplexArithmetic::exponent_of(common::UInt128 x)
{
    int negative = 0, exponent = 0;
    common::UInt128 significand = 0;
    if (!common::softfloat_is_nonzero(x))
        return 0;
    common::softfloat_unpack(x, &negative, &exponent, &significand);
    common::softfloat_normalize(&exponent, &significand);
    return exponent - bias;
}

/* x * 2^by, rounded once: a power beyond binary128's own takes two steps,
   the first of which is exact or leaves nothing for the second */
common::UInt128 ComplexArithmetic::scaled(common::UInt128 x, int by)
{
    if (by < 1 - bias || by > bias) {
        x = times(x, power(by / 2));
        by -= by / 2;
    }
    return times(x, power(by));
}

ComplexArithmetic::Value ComplexArithmetic::product(Value x, Value y)
{
    common::UInt128 ac = times(x.real, y.real);
    common::UInt128 bd = times(x.imag, y.imag);
    common::UInt128 ad = times(x.real, y.imag);
    common::UInt128 bc = times(x.imag, y.real);
    Value made{.real = minus(ac, bd), .imag = plus(ad, bc)};
    if (!is_nan(made))
        return made;
    bool recovers = is_infinite(x) || is_infinite(y);
    if (is_infinite(x)) {
        x = boxed(x);
        y = without_nan(y);
    }
    if (is_infinite(y)) {
        y = boxed(y);
        x = without_nan(x);
    }
    if (!recovers && (is_infinite({.real = ac, .imag = bd}) ||
                      is_infinite({.real = ad, .imag = bc}))) {
        x = without_nan(x);
        y = without_nan(y);
        recovers = true;
    }
    if (!recovers)
        return made;
    return {.real = times(infinity,
                          minus(times(x.real, y.real), times(x.imag, y.imag))),
            .imag = times(infinity,
                          plus(times(x.real, y.imag), times(x.imag, y.real)))};
}

ComplexArithmetic::Value ComplexArithmetic::quotient(Value x, Value y)
{
    /* (the larger part of the divisor; of one NaN, the other) */
    common::UInt128 largest = y.real & ~sign;
    common::UInt128 other = y.imag & ~sign;
    if (common::softfloat_is_nan(largest) ||
        (!common::softfloat_is_nan(other) && other > largest))
        largest = other;
    bool finite = (largest & infinity) != infinity;
    int by = 0;
    if (finite) {
        by = -exponent_of(largest);
        y = {.real = scaled(y.real, by), .imag = scaled(y.imag, by)};
    }
    common::UInt128 divisor =
        plus(times(y.real, y.real), times(y.imag, y.imag));
    auto over = [&] {
        return Value{.real = plus(times(x.real, y.real), times(x.imag, y.imag)),
                     .imag =
                         minus(times(x.imag, y.real), times(x.real, y.imag))};
    };
    Value made = over();
    made.real =
        scaled(operate(common::FloatOperation::Divide, made.real, divisor), by);
    made.imag =
        scaled(operate(common::FloatOperation::Divide, made.imag, divisor), by);
    if (!is_nan(made))
        return made;
    if (divisor == 0 && !is_nan(x)) {
        common::UInt128 signed_infinity = infinity | (y.real & sign);
        return {.real = times(signed_infinity, x.real),
                .imag = times(signed_infinity, x.imag)};
    }
    common::UInt128 factor = 0;
    if (is_infinite(x) && is_finite(y)) {
        x = boxed(x);
        factor = infinity;
    } else if (common::softfloat_is_infinity(largest) && is_finite(x)) {
        y = boxed(y);
    } else {
        return made;
    }
    made = over();
    return {.real = times(factor, made.real), .imag = times(factor, made.imag)};
}

/* [ext:gnu_complex] *, /: a real operand multiplies or divides each part */
bool Evaluator::complex_product(Expression e, Type part,
                                const ComplexOperand &x,
                                const ComplexOperand &y, ConstantValue &real,
                                ConstantValue &imag)
{
    BinaryOperator op = e.binary_operator();
    bool divides = op == BinaryOperator::Divide;
    if (part.is_floating_point()) {
        FundamentalType type = part.representation();
        ComplexArithmetic::Value left{
            .real = context.binary128_of(x.real, type),
            .imag = context.binary128_of(x.imag.value_or(zero_of(part)), type)};
        ComplexArithmetic::Value right{
            .real = context.binary128_of(y.real, type),
            .imag = context.binary128_of(y.imag.value_or(zero_of(part)), type)};
        ComplexArithmetic in_format(context.float_format(type));
        ComplexArithmetic::Value made{};
        if (!y.imag && divides)
            made = in_format.each(common::FloatOperation::Divide, left,
                                  right.real);
        else if (!y.imag)
            made = in_format.each(common::FloatOperation::Multiply, left,
                                  right.real);
        else if (divides)
            made = in_format.quotient(left, right);
        else if (!x.imag)
            made = in_format.each(common::FloatOperation::Multiply, right,
                                  left.real);
        else
            made = in_format.product(left, right);
        if (!in_format.folded)
            return static_cast<bool>(
                unsupported(e, "an operation of an unmodelled result"));
        real = context.floating_value(made.real, type);
        imag = context.floating_value(made.imag, type);
        return true;
    }
    if (!y.imag)
        return part_operation(e, op, part, x.real, y.real, real) &&
               part_operation(e, op, part, *x.imag, y.real, imag);
    if (!x.imag && !divides)
        return part_operation(e, op, part, x.real, y.real, real) &&
               part_operation(e, op, part, x.real, *y.imag, imag);
    ConstantValue a = x.real;
    ConstantValue b = x.imag.value_or(zero_of(part));
    ConstantValue c = y.real;
    ConstantValue d = *y.imag;
    auto times = [&](ConstantValue l, ConstantValue r, ConstantValue &out) {
        return part_operation(e, BinaryOperator::Multiply, part, l, r, out);
    };
    ConstantValue ac, bd, bc, ad;
    if (!times(a, c, ac) || !times(b, d, bd) || !times(b, c, bc) ||
        !times(a, d, ad))
        return false;
    if (!divides)
        return part_operation(e, BinaryOperator::Subtract, part, ac, bd,
                              real) &&
               part_operation(e, BinaryOperator::Add, part, ad, bc, imag);
    ConstantValue cc, dd, under, over, other;
    return times(c, c, cc) && times(d, d, dd) &&
           part_operation(e, BinaryOperator::Add, part, cc, dd, under) &&
           part_operation(e, BinaryOperator::Add, part, ac, bd, over) &&
           part_operation(e, BinaryOperator::Subtract, part, bc, ad, other) &&
           part_operation(e, BinaryOperator::Divide, part, over, under, real) &&
           part_operation(e, BinaryOperator::Divide, part, other, under, imag);
}

bool Evaluator::complex_binary(ConstantAddress place, Type part, Expression e)
{
    BinaryOperator op = e.binary_operator();
    ComplexOperand x, y;
    if (!operand_parts(e, e.left(), x) || !operand_parts(e, e.right(), y))
        return false;
    ConstantValue real, imag;
    if (op == BinaryOperator::Multiply || op == BinaryOperator::Divide) {
        if (!complex_product(e, part, x, y, real, imag))
            return false;
        return store_parts(e, place, part, real, imag);
    }
    if (!part_operation(e, op, part, x.real, y.real, real))
        return false;
    if (x.imag && y.imag) {
        if (!part_operation(e, op, part, *x.imag, *y.imag, imag))
            return false;
    } else if (x.imag) {
        imag = *x.imag;
    } else if (op == BinaryOperator::Add) {
        imag = *y.imag;
    } else {
        Evaluated negated =
            operated(e,
                     context.unary_value(UnaryOperator::Minus, *y.imag,
                                         part.representation()),
                     {});
        if (!negated)
            return false;
        imag = held(negated, part);
    }
    return store_parts(e, place, part, real, imag);
}

/* == and != */
Evaluated Evaluator::complex_compare(Expression e)
{
    ComplexOperand x, y;
    if (!operand_parts(e, e.left(), x) || !operand_parts(e, e.right(), y))
        return {};
    FundamentalType which = x.type.representation();
    ConstantValue imag_of_x = x.imag.value_or(zero_of(x.type));
    ConstantValue imag_of_y = y.imag.value_or(zero_of(x.type));
    Evaluated real =
        operated(e,
                 context.binary_value(BinaryOperator::Equal, x.real, which,
                                      y.real, which),
                 {});
    if (!real)
        return real;
    Evaluated imag =
        operated(e,
                 context.binary_value(BinaryOperator::Equal, imag_of_x, which,
                                      imag_of_y, which),
                 {});
    if (!imag)
        return imag;
    bool equal = real.value && imag.value;
    if (e.binary_operator() == BinaryOperator::NotEqual)
        equal = !equal;
    return value(uint64_t{equal});
}

/* the complex object at `place` given a value only complex types have:
   false, and no failure, when `made` says `e` is another */
bool Evaluator::complex_parts(ConstantAddress place, Type type, Expression e,
                              bool &made)
{
    made = true;
    Type part = type.as_complex()->part().unqualified();
    if (assigning && assigning->operand == e)
        return copy(place, ConstantAddress::from_value(assigning->right.low),
                    type, e);
    switch (e.kind()) {
    case ExpressionKind::Assigned:
        return assigning &&
               copy(place, ConstantAddress::from_value(assigning->before.low),
                    type, e);
    case ExpressionKind::Aggregate: {
        if (!zero_initialize(place, type, e))
            return false;
        uint32_t i = 0;
        for (Expression given : e.arguments()) {
            Evaluated each = prvalue(given);
            if (!each || !store(e, part_at(place, part, i++), part,
                                held(each, given.type())))
                return false;
        }
        return true;
    }
    case ExpressionKind::Unary: {
        ComplexOperand x;
        if (!operand_parts(e, e.operand(), x))
            return false;
        ConstantValue real = x.real;
        ConstantValue imag = *x.imag;
        for (ConstantValue *each : {&real, &imag}) {
            /* (~ negates the imaginary part alone) */
            if (e.unary_operator() == UnaryOperator::Plus ||
                (e.unary_operator() == UnaryOperator::Complement &&
                 each == &real))
                continue;
            Evaluated negated =
                operated(e,
                         context.unary_value(UnaryOperator::Minus, *each,
                                             part.representation()),
                         {});
            if (!negated)
                return false;
            *each = held(negated, part);
        }
        return store_parts(e, place, part, real, imag);
    }
    case ExpressionKind::Binary:
        return complex_binary(place, part, e);
    case ExpressionKind::Conversion: {
        if (e.conversion() == ConversionKind::ToAtomic ||
            e.conversion() == ConversionKind::Identity) {
            made = false;
            return false;
        }
        ComplexOperand x;
        if (!operand_parts(e, e.operand(), x))
            return false;
        std::array<ConstantValue, 2> converted = {zero_of(part), zero_of(part)};
        uint32_t i = 0;
        for (Optional<ConstantValue> each : {Optional(x.real), x.imag}) {
            if (!each) {
                i++;
                continue;
            }
            Evaluated result =
                operated(e,
                         context.converted_value(*each, x.type.representation(),
                                                 part.representation()),
                         *each);
            if (!result)
                return false;
            converted[i++] = held(result, part);
        }
        return store_parts(e, place, part, converted[0], converted[1]);
    }
    /* [expr.post.incr]/1: the value before (the operand named once) */
    case ExpressionKind::PostIncrement: {
        Expression object = e.operand().assigned_object();
        if (object.kind() != ExpressionKind::Name)
            return static_cast<bool>(
                unsupported(e, "a postfix operator on this complex object"));
        Evaluated at = locate(object);
        ConstantValue before;
        return at && copy(place, at.address(), type, e) &&
               assign(e.operand(), before);
    }
    default:
        made = false;
        return false;
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
