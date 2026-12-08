/*
 * What a front end that builds VIR asks of x86-64's stencil builtins
 * (arch/x64/codegen/simd.cpp, include/codegen/gen.h's stencil()).
 */
#ifndef VCC_CODEGEN_X86_STENCIL_H
#define VCC_CODEGEN_X86_STENCIL_H

#include <cstdint>

namespace cc
{
struct Context;
}

namespace codegen
{

/* whether C AST node n is an x86 builtin that is a stencil or one
   instruction: in_block, the operands its asm reads from the block (the
   others are its constants) */
bool x64_stencil_operands(cc::Context *c, uint32_t n, uint32_t *in_block);

} // namespace codegen

#endif
