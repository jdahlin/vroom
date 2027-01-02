/*
 * x86-builtins.h: the builtins that are x86-64 instructions (clang's __builtin_ia32_ functions), for every front end:
 * VIR's x86 operators, or the back end's stencils (arch/x64/codegen/builtin-code.cpp).
 */
#ifndef VCC_CODEGEN_X86_BUILTINS_H
#define VCC_CODEGEN_X86_BUILTINS_H

#include <cstdint>
#include <optional>

#include "codegen/builtin-call.h"
#include "codegen/vector-code.h"
#include "codegen/x86-stencil.h"

namespace codegen::gen
{

/* what a builtin is in the code generator's tables */
struct X86BuiltinMeaning {
    const char *name = "";
    X86StencilCode code;
    /* the operands that the code reads from its block, a bit each; the others are constants in it */
    uint32_t in_block = 0;
    /* ... or the one operator it is */
    X86Operator op;
};
X86BuiltinMeaning x86_builtin_meaning(const X86BuiltinCall &call,
                                      X86Features features);

/* each function's value is the builtin's: a scalar, the address of the object, or an int 0 of none; none: there is no
   code for these operands, and the front end says so */
class X86BuiltinCode
{
  public:
    X86BuiltinCode(FunctionBuilder &builder, VectorCode &vector_code)
        : b(builder), vectors(vector_code)
    {
    }
    /* `meaning`'s code.problem is None, or it is an operator */
    std::optional<Value> call(BuiltinCall &e, const X86BuiltinMeaning &meaning);
    /* the accumulator updated with the low 1, 2, 4 or 8 bytes of the data (a CRC32C) */
    Value checksum(BuiltinCall &e);
    /* pblendvb: the second operand's byte where the third's sign bit is set */
    std::optional<Value> blend_bytes(BuiltinCall &e);

  private:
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
    Vector vector(BuiltinCall &e, uint32_t i);
    /* vector operand i in the register that holds it */
    std::optional<Value> in_register(BuiltinCall &e, uint32_t i);
    Value mask(BuiltinCall &e, uint32_t i);
    std::optional<Value> mask_operator(const char *name, bool lacks_feature,
                                       BuiltinCall &e);
    std::optional<Value> stencil(BuiltinCall &e, const X86BuiltinMeaning &of);
    std::optional<Value> dot_operator(BuiltinCall &e, const X86Operator &op);
    std::optional<Value> mask_memory(BuiltinCall &e, const X86Operator &op);
    std::optional<Value> mixed_operator(BuiltinCall &e, const X86Operator &op);
    std::optional<Value> machine_operator(BuiltinCall &e,
                                          const X86Operator &op);

    FunctionBuilder &b;
    VectorCode &vectors;
};

} // namespace codegen::gen

#endif
