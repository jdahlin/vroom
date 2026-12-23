/*
 * builtin-code.h: the instructions of the builtins that are operations of
 * their own (builtins.cpp
 * the calls).
 */
#pragma once

#include "codegen/gen.h"
#include "../context/lists.h"
#include "../model/function.h"

namespace cplusplus::sema2
{

/* a builtin's operand, evaluated */
struct BuiltinOperand {
    codegen::gen::Value value;
    codegen::gen::Scalar scalar = codegen::gen::Scalar::I32;
    /* of a _BitInt its scalar holds, its width: the bits above are padding;
       0: the scalar's */
    uint32_t width = 0;
};

class BuiltinCode
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;

    BuiltinCode(codegen::gen::FunctionBuilder &b, vir::Target target,
                bool popcount)
        : b(b), x86(target == vir::Target::X8664linux), popcount(popcount)
    {
    }

    /* the bit counts, swaps and rotations of one integer, as `to` */
    Value bits(BuiltinId id, BuiltinOperand of, Scalar to);
    /* bits() of zero is `of_zero` instead */
    Value bits_or(BuiltinId id, BuiltinOperand of, Value of_zero, Scalar to);
    Value rotate(BuiltinOperand of, BuiltinOperand count, bool right);
    /* x o y in infinite precision stored at `at`, an object of `to`;
       whether it does not fit (a Bool) */
    Value overflow(Binary o, BuiltinOperand x, BuiltinOperand y, Value at,
                   Scalar to);
    /* x + y + carry, or x - y - carry (unsigned, of one type), and the
       carry out stored at `at` */
    Value carry(bool subtract, BuiltinOperand x, Value y, Value carried,
                Value at);
    /* the classifications of a float or double, an int */
    Value copy_sign(BuiltinOperand x, BuiltinOperand sign);
    Value classification(BuiltinId id, BuiltinOperand of, uint64_t classes);
    Value classify(const ScratchFrame<Value> &answers, BuiltinOperand of);
    Value comparison(BuiltinId id, Value x, Value y);
    Value alignment(BuiltinId id, BuiltinOperand of, BuiltinOperand boundary);

  private:
    Value word(uint64_t value);
    Value op(Binary o, Value x, Value y);
    /* whether x c y, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y);
    Value chosen(Value condition, Value yes, Value no);
    Value count_zeros(vir::Op bit, Value of);

    codegen::gen::FunctionBuilder &b;
    bool x86;
    bool popcount;
};

} // namespace cplusplus::sema2
