/*
 * x86-builtins.h: the builtins that are x86-64 instructions (clang's
 * __builtin_ia32_ functions and those its headers only declare): VIR's x86
 * operators, inline asm, or the back end's stencils.
 */
#pragma once

#include "called-builtin.h"
#include "vectors.h"

namespace cplusplus::sema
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

    Value refuse(Expression e, const char *what);
    Value add_carry(Expression e);
    Value destination(Expression e, Optional<Value> into);
    codegen::gen::X86BuiltinCode code()
    {
        return {b, vectors};
    }
    Value made(Expression e, const codegen::gen::X86BuiltinMeaning &meaning,
               CalledBuiltin &call);
    /* the pcmpistr and pcmpestr functions */
    Value string_compare(const char *flag, Expression e, Optional<Value> into);
    Value lanes(X86Operation operation, Expression e, Optional<Value> into);

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    VectorLowering vectors;
};

} // namespace cplusplus::sema
