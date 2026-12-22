/*
 * builtin-code.h: the instructions of the builtins that are operations of
 * their own (builtins.cpp the calls, atomic-operations.cpp the atomics).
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

    /* (atomic-operations.cpp) the object at `at` has the type `held`, of
       `size` bytes; the values pass as the type is held in a register */
    struct Atomic {
        Value at;
        uint32_t size = 4;
        Scalar held = Scalar::I32;
    };
    void atomic_store(const Atomic &object, Value v);
    Value atomic_load(const Atomic &object);
    Value atomic_exchange(const Atomic &object, Value v);
    /* the operation of `id`: the value before or after it */
    Value atomic_operation(BuiltinId id, const Atomic &object, Value operand);
    /* the old value; `same`: whether it was `expected`, a Bool */
    Value atomic_compare_exchange(const Atomic &object, Value expected,
                                  Value desired, Value &same);
    /* the bits of a value of the object's type, and of one at `at` */
    Value atomic_bits(const Atomic &object, Value v);
    Value loaded_bits(const Atomic &object, Value at);
    /* ... of the object at `expected`, where the old value is written when
       it was another, and `desired`, bits: whether it was exchanged */
    Value atomic_compare_exchange_at(const Atomic &object, Value expected,
                                     Value desired);
    /* __atomic_load, _store and _exchange: the values in objects */
    void atomic_move(BuiltinId id, const Atomic &object, Value first,
                     Value second);

  private:
    Value word(uint64_t value);
    Value op(Binary o, Value x, Value y);
    /* whether x c y, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y);
    Value chosen(Value condition, Value yes, Value no);
    Value count_zeros(vir::Op bit, Value of);
    Value narrowed(const Atomic &object, Value v);
    Value to_bits(const Atomic &object, Value v);
    Value from_bits(const Atomic &object, Value v);
    static codegen::gen::Place place(const Atomic &object, Value at);

    codegen::gen::FunctionBuilder &b;
    bool x86;
    bool popcount;
};

} // namespace cplusplus::sema2
