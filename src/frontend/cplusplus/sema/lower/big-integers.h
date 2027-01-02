/*
 * big-integers.h: [ext:clang_bit_int] a _BitInt wider than 128 bits to VIR
 * (codegen/big-integers.h).  An expression's value is the object's address,
 * as an __int128's is (wide.cpp).
 */
#pragma once

#include "codegen/big-integers.h"
#include "lowering.h"

namespace cplusplus::sema
{

class BigIntegerLowering
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;
    using FunctionBuilder = codegen::gen::FunctionBuilder;

    BigIntegerLowering(Lowering &lowering, FunctionBuilder &b)
        : lowering(lowering), b(b), integers(b, lowering.passing_rules())
    {
    }
    /* the prvalue `e` of a wide type made at `at`; false: one any object is
       made by */
    bool initialize(Expression e, Value at);
    void store_constant(Value at, ConstantValue value, Type type);
    /* the bits above the width of the object at `at` */
    void extend(Type type, Value at);
    Value to_scalar(Value from, Type type, Scalar to)
    {
        return integers.to_scalar(of(from, type), to);
    }
    Value compare(codegen::gen::Compare c, Value x, Value y, Type operands)
    {
        return integers.compare(c, of(x, operands), of(y, operands));
    }
    /* the object's words, of which either may be volatile */
    void copy(Type type, Value to, Value from, bool to_volatile,
              bool from_volatile)
    {
        integers.copy(to, of(from, type), to_volatile, from_volatile);
    }
    /* a call of a builtin with an operand, or a result, of a wide type */
    static bool is_builtin(const Lowering &lowering, Expression call);
    Value builtin(Expression call, Optional<Value> into);
    /* an elementwise builtin's value, made at `at`; false: it is not
       lowered */
    bool elementwise(Expression e, Value at);

  private:
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;
    using Words = codegen::gen::Words;

    Words of(Value at, Type type) const;
    /* the integer a value of `type` is, in words of its own */
    Words number(Value value, Type type);
    /* x op y stored at `at`, an object of `result`: whether that is not the
       exact number, a Bool */
    Value overflows(Binary op, Words x, Words y, Type result, Value at);
    void binary(Expression e, Value at);
    void convert(Value out, Type to, Value from, Type type);
    bool conversion(Expression e, Value at);

    Lowering &lowering;
    FunctionBuilder &b;
    codegen::gen::BigIntegers integers;
};

} // namespace cplusplus::sema
