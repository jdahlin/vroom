/*
 * inline-assembly.h: [ext:gnu_asm_statements] an asm statement to VIR (SPEC-vir.md
 * 8.6): its operands, for the library's inline assembly (codegen/assembly-code.h).
 */
#pragma once

#include "lowering.h"

namespace cplusplus::sema
{

class AssemblyLowering
{
  public:
    AssemblyLowering(Lowering &lowering, codegen::gen::FunctionBuilder &b,
                     Statement written);
    void statement();

  private:
    bool refuse(const char *what);
    uint32_t record();
    Optional<Expression> designated(Expression e);
    void keep_register(const char *written, size_t length);
    void keep_variable_register(Expression e);
    void describe(Expression e, codegen::gen::AssemblyOperand &made);
    codegen::gen::Value value_in_memory(Expression expression);
    codegen::gen::Place place(Expression e,
                              const codegen::gen::AssemblyOperand &o);
    codegen::gen::Place object(Expression e,
                               const codegen::gen::AssemblyOperand &o);

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    Location at;
    Assembly assembly;
    /* the statement's strings, a 0 behind each, and the registers' names as the target spells them */
    OwnedBuffer pool;
    OwnedArray<const char *> clobbers;
    OwnedArray<Expression> expressions;
    OwnedArray<codegen::gen::AssemblyOperand> operands;
    uint32_t label_count = 0;
};

} // namespace cplusplus::sema
