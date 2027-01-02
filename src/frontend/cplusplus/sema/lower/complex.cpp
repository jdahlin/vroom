/*
 * complex.cpp: [ext:gnu_complex] complex values to VIR (complex.h).
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::is_half;
using codegen::gen::Passing;
using codegen::gen::Runtime;
using codegen::gen::Value;
using codegen::gen::WideKind;

bool ComplexLowering::refuse(Expression e, const char *what)
{
    lowering.refuse(e.where(), "ext:gnu_complex", what);
    return false;
}

Optional<ComplexLowering::Part> ComplexLowering::part(Type type)
{
    if (auto complex = type.as_complex())
        type = complex->part();
    Part p{.type = type.unqualified()};
    auto layout = lowering.context.layout(p.type);
    if (!layout)
        return none_value;
    p.size = static_cast<uint32_t>(layout->size);
    if (lowering.is_wide(p.type)) {
        p.held = lowering.wide_kind(p.type);
        return p;
    }
    auto scalar = lowering.scalar_of(p.type);
    if (!scalar)
        return none_value;
    p.scalar = *scalar;
    return p;
}

ComplexLowering::Value ComplexLowering::load(const Part &p, Value at,
                                             bool is_volatile)
{
    if (p.held != WideKind::None) {
        Value made = lowering.temporary(p.type, b);
        b.copy(made, p.size, at, p.size, p.size);
        return made;
    }
    return b.load({.address = at,
                   .scalar = p.scalar,
                   .align = p.size,
                   .is_volatile = is_volatile});
}

void ComplexLowering::store(const Part &p, Value at, Value v, bool is_volatile)
{
    if (p.held != WideKind::None) {
        b.copy(at, p.size, v, p.size, p.size);
        return;
    }
    b.store({.address = at,
             .scalar = p.scalar,
             .align = p.size,
             .is_volatile = is_volatile},
            v);
}

/* a real prvalue's value: a scalar's, or the object's address */
ComplexLowering::Value ComplexLowering::part_value(Expression e, const Part &p)
{
    if (p.held != WideKind::None)
        return lowering.wide_address(e, b);
    return lowering.expression(e, b);
}

ComplexLowering::Value ComplexLowering::zero(const Part &p)
{
    if (p.held != WideKind::None) {
        Value made = lowering.temporary(p.type, b);
        b.fill(made, p.size, 0, p.size);
        return made;
    }
    return b.convert(b.integer(vir::Type::I32, 0), Scalar::I32, p.scalar);
}

Optional<ComplexLowering::Pair> ComplexLowering::operand(Expression e)
{
    auto p = part(e.type());
    if (!p) {
        (void)refuse(e, "lowering a complex value of this type");
        return none_value;
    }
    if (!e.type().as_complex())
        return Pair{.real = part_value(e, *p), .imag = none_value};
    Value at = lowering.wide_address(e, b);
    Value real = load(*p, at, false);
    return Pair{.real = real, .imag = load(*p, b.offset(at, p->size), false)};
}

/* a real operand has no imaginary part: zero */
ComplexLowering::Value ComplexLowering::imaginary(const Pair &x, const Part &p)
{
    if (x.imag)
        return *x.imag;
    return zero(p);
}

void ComplexLowering::store_pair(const Part &p, Value at, const Pair &x)
{
    store(p, at, x.real, false);
    store(p, b.offset(at, p.size), imaginary(x, p), false);
}

/* an integer part narrower than the register is kept as its own width */
ComplexLowering::Value ComplexLowering::truncate(Value v, const Part &p)
{
    if (codegen::gen::scalar_is_float(p.scalar) || p.size >= 4)
        return v;
    return b.convert(v, Scalar::I32, p.scalar);
}

ComplexLowering::Value ComplexLowering::convert(Value v, const Part &from,
                                                const Part &to)
{
    if (from.type == to.type)
        return v;
    if (from.held != WideKind::None && to.held != WideKind::None) {
        Value made = lowering.temporary(to.type, b);
        lowering.wide(b).convert(made, to.held, v, from.held);
        return made;
    }
    if (from.held != WideKind::None)
        return lowering.wide(b).to_scalar(v, from.held, to.scalar);
    if (to.held != WideKind::None) {
        Value made = lowering.temporary(to.type, b);
        lowering.wide(b).from_scalar(v, from.scalar, made, to.held);
        return made;
    }
    return b.convert(v, from.scalar, to.scalar);
}

ComplexLowering::Value ComplexLowering::arithmetic(BinaryOperator op, Value x,
                                                   Value y, const Part &p)
{
    if (p.held != WideKind::None) {
        Value made = lowering.temporary(p.type, b);
        lowering.wide(b).float_arithmetic(*arithmetic_operator(op), p.held,
                                          made, x, y);
        return made;
    }
    Binary made = Binary::Add;
    if (op == BinaryOperator::Subtract)
        made = Binary::Sub;
    else if (op == BinaryOperator::Multiply)
        made = Binary::Mul;
    else if (op == BinaryOperator::Divide)
        made = Binary::Div;
    bool is_signed = p.type.is_integral() &&
                     lowering.context.is_signed(p.type.representation());
    return truncate(b.binary(made, x, y, is_signed, is_signed), p);
}

ComplexLowering::Value ComplexLowering::negate(Value x, const Part &p)
{
    if (p.held != WideKind::None) {
        Value made = lowering.temporary(p.type, b);
        lowering.wide(b).negate(made, x, p.held);
        return made;
    }
    if (codegen::gen::scalar_is_float(p.scalar))
        return b.negate(x);
    return arithmetic(BinaryOperator::Subtract, zero(p), x, p);
}

ComplexLowering::Value ComplexLowering::equal(Compare c, Value x, Value y,
                                              const Part &p)
{
    if (p.held != WideKind::None)
        return lowering.wide(b).compare(c, x, y, p.held);
    return b.compare(c, x, y, false);
}

/* the helper of a product or quotient of parts of `p`'s format */
static Runtime annex_g(WideKind held, codegen::gen::Scalar scalar, bool divides)
{
    Runtime product = Runtime::Muldc3;
    Runtime quotient = Runtime::Divdc3;
    if (held == WideKind::X87) {
        product = Runtime::Mulxc3;
        quotient = Runtime::Divxc3;
    } else if (held == WideKind::Binary128) {
        product = Runtime::Multc3;
        quotient = Runtime::Divtc3;
    } else if (scalar == codegen::gen::Scalar::F32) {
        product = Runtime::Mulsc3;
        quotient = Runtime::Divsc3;
    }
    if (divides)
        return quotient;
    return product;
}

/* [ext:gnu_complex] Annex G's product or quotient: the helper called as a
   function of the four parts returning the complex value, to `at` */
void ComplexLowering::runtime(Expression e, const Part &p, const Pair &x,
                              const Pair &y, Value at)
{
    Type type = e.type().unqualified();
    Lowering::Passed result;
    if (!lowering.passed_as(type, true, result) || !result.aggregate) {
        (void)refuse(e, "lowering this operation of complex values");
        return;
    }
    codegen::gen::Signature shape;
    if (lowering.back_end.microsoft_convention())
        shape.microsoft();
    shape.result(result.passing);
    OwnedArray<Value> words;
    if (result.passing.kind == Passing::Kind::Result)
        words.append(at);
    Value real_of_y = y.real;
    Value imag_of_x = imaginary(x, p);
    Value imag_of_y = imaginary(y, p);
    for (Value part : {x.real, imag_of_x, real_of_y, imag_of_y}) {
        if (p.held == WideKind::None) {
            shape.parameter(p.scalar);
            words.append(b.to_piece(part, p.scalar));
            continue;
        }
        Passing one = lowering.wide(b).passing(p.held, false);
        shape.parameter(one);
        if (one.kind == Passing::Kind::Memory) {
            words.append(part);
            continue;
        }
        std::array<Value, 4> pieces;
        b.load_pieces(one, part, p.size, pieces.data());
        for (uint32_t i = 0; i < one.pieces; i++)
            words.append(pieces[i]);
    }
    bool divides = e.binary_operator() == BinaryOperator::Divide;
    Value callee = b.symbol_address(
        codegen::gen::runtime_reference(annex_g(p.held, p.scalar, divides)));
    std::array<Value, 4> pieces;
    b.call(callee, shape, words.data(), words.size(), &result.passing,
           pieces.data());
    if (result.passing.kind == Passing::Kind::Registers)
        b.store_pieces(
            result.passing, at,
            static_cast<uint32_t>(lowering.context.layout(type)->alignment),
            pieces.data());
}

/* [expr.mul]: of complex operands (one real multiplies or divides each
   part) */
void ComplexLowering::product(Expression e, const Part &p, const Pair &x,
                              const Pair &y, Value at)
{
    BinaryOperator op = e.binary_operator();
    bool divides = op == BinaryOperator::Divide;
    if (!y.imag) {
        Value imag = arithmetic(op, *x.imag, y.real, p);
        store_pair(p, at,
                   {.real = arithmetic(op, x.real, y.real, p), .imag = imag});
        return;
    }
    if (!x.imag && !divides) {
        Value real = arithmetic(op, x.real, y.real, p);
        store_pair(p, at,
                   {.real = real, .imag = arithmetic(op, x.real, *y.imag, p)});
        return;
    }
    bool is_floating = p.type.is_floating_point();
    if (is_floating && divides) {
        runtime(e, p, x, y, at);
        return;
    }
    Value a = x.real;
    Value d = *y.imag;
    Value c = y.real;
    Value imag_of_x = imaginary(x, p);
    auto times = [&](Value l, Value r) {
        return arithmetic(BinaryOperator::Multiply, l, r, p);
    };
    Value real, imag;
    if (!divides) {
        Value ac = times(a, c);
        real = arithmetic(BinaryOperator::Subtract, ac, times(imag_of_x, d), p);
        Value ad = times(a, d);
        imag = arithmetic(BinaryOperator::Add, ad, times(imag_of_x, c), p);
    } else {
        /* (clang's: (ac + bd) / (cc + dd), (bc - ad) / (cc + dd)) */
        Value ac = times(a, c);
        Value over =
            arithmetic(BinaryOperator::Add, ac, times(imag_of_x, d), p);
        Value cc = times(c, c);
        Value under = arithmetic(BinaryOperator::Add, cc, times(d, d), p);
        Value bc = times(imag_of_x, c);
        Value other = arithmetic(BinaryOperator::Subtract, bc, times(a, d), p);
        real = arithmetic(BinaryOperator::Divide, over, under, p);
        imag = arithmetic(BinaryOperator::Divide, other, under, p);
    }
    store_pair(p, at, {.real = real, .imag = imag});
    if (!is_floating)
        return;
    /* (Annex G: an infinite operand gives an infinite product, which the helper finds; only then
       are both parts NaN, as clang tests) */
    codegen::gen::Label imaginary_test = b.label();
    codegen::gen::Label recovers = b.label();
    codegen::gen::Label joined = b.label();
    b.branch_if(equal(Compare::Ne, real, real, p), imaginary_test, joined);
    b.place(imaginary_test);
    b.branch_if(equal(Compare::Ne, imag, imag, p), recovers, joined);
    b.place(recovers);
    runtime(e, p, x, y, at);
    b.branch(joined);
    b.place(joined);
}

/* [expr.add], [expr.mul] of operands one of which is complex: a real one
   has no imaginary part to add */
bool ComplexLowering::binary(Expression e, Value at)
{
    auto p = part(e.type());
    BinaryOperator op = e.binary_operator();
    if (op != BinaryOperator::Add && op != BinaryOperator::Subtract &&
        op != BinaryOperator::Multiply && op != BinaryOperator::Divide)
        return refuse(e, "lowering this operator of complex values");
    if (!p || is_half(p->held))
        return refuse(e, "lowering arithmetic of complex _Float16 values");
    auto x = operand(e.left());
    auto y = operand(e.right());
    if (!x || !y)
        return false;
    if (op == BinaryOperator::Multiply || op == BinaryOperator::Divide) {
        product(e, *p, *x, *y, at);
        return true;
    }
    Pair made = {.real = arithmetic(op, x->real, y->real, *p),
                 .imag = none_value};
    if (x->imag && y->imag)
        made.imag = arithmetic(op, *x->imag, *y->imag, *p);
    else if (x->imag)
        made.imag = x->imag;
    else if (op == BinaryOperator::Add)
        made.imag = y->imag;
    else
        made.imag = negate(*y->imag, *p);
    store_pair(*p, at, made);
    return true;
}

void ComplexLowering::store_volatile(Expression e, Value from, Value at)
{
    auto p = part(e.assigned_object().type());
    if (!p || p->held != WideKind::None) {
        (void)refuse(e,
                     "lowering an assignment to this volatile complex value");
        return;
    }
    Value real = load(*p, from, false);
    Value imag = load(*p, b.offset(from, p->size), false);
    store(*p, at, real, true);
    store(*p, b.offset(at, p->size), imag, true);
}

bool ComplexLowering::initialize(Expression e, Value at)
{
    auto p = part(e.type());
    if (!p) {
        (void)refuse(e, "lowering a complex value of this type");
        return true;
    }
    uint32_t size = 2 * p->size;
    switch (e.kind()) {
    case ExpressionKind::LvalueToRvalue: {
        Expression from = e.operand();
        Value source = lowering.address(from, b);
        if (!from.type().is_volatile()) {
            b.copy(at, p->size, source, lowering.alignment_of(from, p->size),
                   size);
            return true;
        }
        if (p->held != WideKind::None) {
            (void)refuse(e, "lowering a read of this volatile complex value");
            return true;
        }
        Value real = load(*p, source, true);
        Value imag = load(*p, b.offset(source, p->size), true);
        store_pair(*p, at, {.real = real, .imag = imag});
        return true;
    }
    case ExpressionKind::Aggregate: {
        b.fill(at, p->size, 0, size);
        uint32_t i = 0;
        for (Expression element : e.arguments()) {
            Value v = part_value(element, *p);
            store(*p, b.offset(at, i * p->size), v, false);
            i++;
        }
        return true;
    }
    case ExpressionKind::ValueInitialize:
        b.fill(at, p->size, 0, size);
        return true;
    case ExpressionKind::Binary:
        (void)binary(e, at);
        return true;
    case ExpressionKind::Unary: {
        if (e.unary_operator() == UnaryOperator::Plus) {
            lowering.initialize_object(e.operand(), at, false, b);
            return true;
        }
        if (is_half(p->held)) {
            (void)refuse(e, "lowering arithmetic of complex _Float16 values");
            return true;
        }
        auto x = operand(e.operand());
        if (!x)
            return true;
        Value imag = negate(*x->imag, *p);
        Value real = x->real;
        if (e.unary_operator() == UnaryOperator::Minus)
            real = negate(real, *p);
        store_pair(*p, at, {.real = real, .imag = imag});
        return true;
    }
    case ExpressionKind::Conversion: {
        ConversionKind kind = e.conversion();
        if (kind == ConversionKind::ToAtomic)
            return false;
        auto from = part(e.operand().type());
        if (!from || (from->type != p->type &&
                      (is_half(p->held) || is_half(from->held)))) {
            (void)refuse(e, "lowering a conversion of complex _Float16 values");
            return true;
        }
        auto x = operand(e.operand());
        if (!x)
            return true;
        Pair made = {.real = convert(x->real, *from, *p), .imag = none_value};
        if (x->imag)
            made.imag = convert(*x->imag, *from, *p);
        store_pair(*p, at, made);
        return true;
    }
    /* [expr.post.incr]/1: the value before */
    case ExpressionKind::PostIncrement:
        (void)lowering.assign(e.operand(), b);
        b.copy(at, p->size, *lowering.last_old_left, p->size, size);
        return true;
    default:
        return false;
    }
}

ComplexLowering::Value ComplexLowering::compare(Expression e)
{
    Type type = e.left().type();
    if (!type.as_complex())
        type = e.right().type();
    auto p = part(type);
    if (!p || is_half(p->held)) {
        (void)refuse(e, "lowering a comparison of complex _Float16 values");
        return b.integer(vir::Type::I32, 0);
    }
    auto x = operand(e.left());
    auto y = operand(e.right());
    if (!x || !y)
        return b.integer(vir::Type::I32, 0);
    Compare c = Compare::Eq;
    Binary joined = Binary::And;
    if (e.binary_operator() == BinaryOperator::NotEqual) {
        c = Compare::Ne;
        joined = Binary::Or;
    }
    Value imag_of_x = imaginary(*x, *p);
    Value imag_of_y = imaginary(*y, *p);
    Value real = equal(c, x->real, y->real, *p);
    return b.binary(joined, real, equal(c, imag_of_x, imag_of_y, *p), false,
                    false);
}

ComplexLowering::Value ComplexLowering::converted(Expression e)
{
    auto from = part(e.operand().type());
    auto x = operand(e.operand());
    auto to = lowering.scalar_of(e.type());
    if (!from || !x || !to || is_half(from->held)) {
        (void)refuse(e, "lowering this conversion of a complex value");
        return b.integer(vir::Type::I32, 0);
    }
    if (e.conversion() != ConversionKind::Boolean) {
        auto made = part(e.type());
        return convert(x->real, *from, *made);
    }
    Value real = equal(Compare::Ne, x->real, zero(*from), *from);
    Value imag = equal(Compare::Ne, *x->imag, zero(*from), *from);
    return b.binary(Binary::Or, real, imag, false, false);
}

ComplexLowering::Value ComplexLowering::part_address(Expression e)
{
    Expression whole = e.operand();
    auto p = part(whole.type());
    Value at = lowering.wide_address(whole, b);
    if (e.kind() == ExpressionKind::Unary &&
        e.unary_operator() == UnaryOperator::Imag)
        return b.offset(at, p->size);
    return at;
}

void ComplexLowering::copy_part(Expression e, Value at)
{
    auto p = part(e.type());
    b.copy(at, p->size, part_address(e), p->size, p->size);
}

/* [expr.ass]/2, /6: the left operand's object given the right operand's
   value */
Value Lowering::assign_complex(Expression e, codegen::gen::FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    ObjectLayout layout = *context.layout(object.type());
    Value right = expression(e.assigned_operand(), b);
    Value left = address(object, b);
    uint32_t alignment = alignment_of(object, layout.alignment);
    Value assigned = right;
    if (!(e.assigned_value() == e.assigned_operand())) {
        Optional<Value> old_left;
        if (e.compound_operator()) {
            old_left = temporary(object.type(), b);
            b.copy(*old_left, layout.alignment, left, alignment, layout.size);
        }
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old_left});
        last_old_left = old_left;
        assigned = expression(e.assigned_value(), b);
        /* (a nested assignment's is not this one's) */
        last_old_left = old_left;
    }
    if (!object.type().is_volatile()) {
        b.copy(left, alignment, assigned, layout.alignment, layout.size);
        return left;
    }
    ComplexLowering code(*this, b);
    code.store_volatile(e, assigned, left);
    return left;
}

} // namespace cplusplus::sema

} // extern "C++"
