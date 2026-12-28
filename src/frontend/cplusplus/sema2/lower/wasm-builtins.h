/*
 * wasm-builtins.h: clang's __builtin_wasm_ functions
 * (frontend/wasm-builtins.h), each one instruction or two.
 */
#pragma once

#include "vectors.h"

namespace cplusplus::sema2
{

class WasmBuiltins
{
  public:
    using Value = codegen::gen::Value;

    WasmBuiltins(Lowering &lowering, codegen::gen::FunctionBuilder &b)
        : lowering(lowering), b(b), vectors(lowering, b)
    {
    }
    /* a call of one: its value, or the address of the vector it returns
       (`into`, or a temporary) */
    Value call(Expression e, Optional<Value> into);

  private:
    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    VectorLowering vectors;
};

} // namespace cplusplus::sema2
