/*
 * complex.h: [ext:gnu_complex] complex values to VIR.  A complex value is
 * the address of an object of its two parts, the real one first, as a
 * class's is; a part of long double, __float128 or _Float16 is itself an
 * object.  Sums and differences are the parts'; a product or quotient of
 * two complex values of a floating-point type is Annex G's, the run-time
 * library's.
 */
#pragma once

#include "lowering.h"

namespace cplusplus::sema2
{

class ComplexLowering
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;

    ComplexLowering(Lowering &lowering, codegen::gen::FunctionBuilder &b)
        : lowering(lowering), b(b)
    {
    }
    /* the complex prvalue `e` stored at `at`; false: `e` is of a kind that
       makes a complex value as it makes a class's (a call, a conditional) */
    bool initialize(Expression e, Value at);
    /* == or != of operands one of which is complex */
    Value compare(Expression e);
    /* a complex value converted to bool or to its real part's scalar */
    Value converted(Expression e);
    /* the address of the part __real__ or __imag__ names */
    Value part_address(Expression e);
    /* the part __real__ or __imag__ names, or the real part a cast takes,
       of a part held in memory, copied to `at` */
    void copy_part(Expression e, Value at);
    /* the value at `from` assigned to a volatile object at `at` */
    void store_volatile(Expression e, Value from, Value at);

  private:
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;
    /* a type of a part: a scalar, or (`held`) an object */
    struct Part {
        Type type;
        WideKind held = WideKind::None;
        Scalar scalar = Scalar::I32;
        uint32_t size = 0;
    };
    /* an operand's parts: `imag` none of a real one */
    struct Pair {
        Value real;
        Optional<Value> imag;
    };

    Optional<Part> part(Type type);
    Value load(const Part &p, Value at, bool is_volatile);
    void store(const Part &p, Value at, Value v, bool is_volatile);
    Optional<Pair> operand(Expression e);
    void store_pair(const Part &p, Value at, const Pair &x);
    Value part_value(Expression e, const Part &p);
    Value zero(const Part &p);
    Value imaginary(const Pair &x, const Part &p);
    Value convert(Value v, const Part &from, const Part &to);
    Value arithmetic(BinaryOperator op, Value x, Value y, const Part &p);
    Value negate(Value x, const Part &p);
    Value equal(Compare c, Value x, Value y, const Part &p);
    Value truncate(Value v, const Part &p);
    bool binary(Expression e, Value at);
    void product(Expression e, const Part &p, const Pair &x, const Pair &y,
                 Value at);
    void runtime(Expression e, const Part &p, const Pair &x, const Pair &y,
                 Value at);
    bool refuse(Expression e, const char *what);

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
};

} // namespace cplusplus::sema2
