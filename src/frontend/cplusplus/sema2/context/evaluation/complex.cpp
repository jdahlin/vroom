/*
 * complex.cpp: [ext:gnu_complex] complex values in constant evaluation
 * (evaluator.h).  A complex value is the address of an object of the
 * evaluation, its real part then its imaginary one.
 */
#include "evaluator.h"
#include "common/softfloat.h"
#include <array>

namespace cplusplus::sema2
{

/* the address of part `i` of a complex object of parts of type `part` */
ConstantAddress Evaluator::part_at(ConstantAddress complex, Type part,
                                   uint32_t i) const
{
    auto size = static_cast<uint32_t>(context.layout(part)->size);
    return complex.moved(i * size);
}

/* a complex prvalue as an object: its address */
Evaluated Evaluator::complex_value(Expression e)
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

/* whether a floating-point part is zero or of a magnitude between 2^-30 and
   2^30, where Annex G's scaling and its recovery of infinities change no
   product or quotient */
static bool moderate(ConstantValue x, FundamentalType type)
{
    uint64_t exponent = x.low >> 52 & 0x7ff;
    uint64_t bias = 0x3ff;
    bool zero = !(x.low << 1);
    if (has_two_words(type)) {
        exponent = x.high >> 48 & 0x7fff;
        bias = 0x3fff;
        zero = !(x.high << 1) && !x.low;
    }
    return zero || (exponent >= bias - 30 && exponent <= bias + 30);
}

/* [ext:gnu_complex] *, /: a real operand multiplies or divides each part */
bool Evaluator::complex_product(Expression e, Type part,
                                const ComplexOperand &x,
                                const ComplexOperand &y, ConstantValue &real,
                                ConstantValue &imag)
{
    BinaryOperator op = e.binary_operator();
    bool divides = op == BinaryOperator::Divide;
    if (!y.imag)
        return part_operation(e, op, part, x.real, y.real, real) &&
               part_operation(e, op, part, *x.imag, y.real, imag);
    if (!x.imag && !divides)
        return part_operation(e, op, part, x.real, y.real, real) &&
               part_operation(e, op, part, x.real, *y.imag, imag);
    ConstantValue a = x.real;
    ConstantValue b = ConstantValue::of(0);
    if (x.imag)
        b = *x.imag;
    else if (has_two_words(part.representation()))
        b = ConstantValue::of_bits(common::softfloat_of_double(0.0));
    ConstantValue c = y.real;
    ConstantValue d = *y.imag;
    if (part.is_floating_point())
        for (ConstantValue each : {a, b, c, d})
            if (!moderate(each, part.representation()))
                return static_cast<bool>(
                    unsupported(e, "this product or quotient of complex "
                                   "values"));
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
    ConstantValue nothing = ConstantValue::of(0);
    if (has_two_words(which))
        nothing = ConstantValue::of_bits(common::softfloat_of_double(0.0));
    ConstantValue imag_of_x = nothing;
    if (x.imag)
        imag_of_x = *x.imag;
    ConstantValue imag_of_y = nothing;
    if (y.imag)
        imag_of_y = *y.imag;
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
        ConstantValue nothing = ConstantValue::of(0);
        if (has_two_words(part.representation()))
            nothing = ConstantValue::of_bits(common::softfloat_of_double(0.0));
        std::array<ConstantValue, 2> converted = {nothing, nothing};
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
