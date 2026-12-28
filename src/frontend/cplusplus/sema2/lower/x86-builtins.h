/*
 * x86-builtins.h: the builtins that are x86-64 instructions (clang's
 * __builtin_ia32_ functions and those its headers only declare): VIR's x86
 * operators, inline asm, or the back end's stencils.
 */
#pragma once

#include "vectors.h"

namespace cplusplus::sema2
{

class X86Builtins
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;

    X86Builtins(Lowering &lowering, codegen::gen::FunctionBuilder &b)
        : lowering(lowering), b(b), vectors(lowering, b)
    {
    }
    /* a call of a BuiltinId::X86 function: its value, or the address of the
       vector it returns (`into`, or a temporary) */
    Value call(Expression e, Optional<Value> into);
    /* `operation`, an instruction on general registers; none: it is not one */
    Optional<Value> instruction(X86Operation operation, Expression e);
    /* the elementwise builtin `name` of e's operands as the back end's
       stencil; none: the back end has none */
    Optional<Value> generic(const char *name, Expression e,
                            Optional<Value> into);

  private:
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;
    using Vector = VectorLowering::Vector;

    enum class MaskOperation : uint8_t {
        Copy,
        Not,
        AndNot,
        And,
        Or,
        ExclusiveOr,
        ExclusiveNor,
        Add,
        NoneOfEither, /* 1 when neither has a bit */
        AllOfEither,  /* ... when each bit is in one of them */
        NoneOfBoth,
        NoneBeyond, /* ... when the first has each bit of the second */
        ShiftLeft,
        ShiftRight,
        LeadingZeros,
        TrailingZeros,
        ZeroHigh,
        Gather,
        Scatter,
    };

    Value refuse(Expression e, const char *what);
    Scalar mask_scalar(Expression e) const;
    Optional<Value> mask_operator(const char *name, Expression e);
    Value checksum(Expression e);
    Value add_carry(Expression e);
    Value destination(Expression e, Optional<Value> into);
    BackEnd::InstructionType type_of(Type type) const;
    Value stencil(Expression e, const BackEnd::Stencil &stencil,
                  Optional<Value> into);
    Value mask_memory(Expression e, const ::codegen::X86Operator &op,
                      Optional<Value> into);
    Value dot_operator(Expression e, const ::codegen::X86Operator &op,
                       Optional<Value> into);
    Value mixed_operator(Expression e, const ::codegen::X86Operator &op,
                         Optional<Value> into);
    Value machine_operator(Expression e, const ::codegen::X86Operator &op,
                           Optional<Value> into);
    bool blend_bytes(Expression e, Value to);
    /* the pcmpistr and pcmpestr functions */
    Value string_compare(const char *flag, Expression e, Optional<Value> into);
    /* the operations of lanes the code generator knows as no x86 builtin */
    Value lanes(X86Operation operation, Expression e, Optional<Value> into);
    bool shuffled(X86Operation operation, Expression e, const Vector &out,
                  const VectorLowering::Operands &from, uint64_t control);
    bool shifted(X86Operation operation, Expression e, const Vector &out,
                 const Vector &x);
    void to_integers(const Vector &out, const Vector &x);
    void compared(X86Operation operation, const Vector &out, const Vector &x,
                  const Vector &y);

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    VectorLowering vectors;
};

} // namespace cplusplus::sema2
