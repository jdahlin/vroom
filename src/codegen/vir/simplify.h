/* What the simplifier on VIR (vir/pass/simplify.cpp) asks the compiler (simplify.cpp). */
#ifndef VCC_CODEGEN_VIR_SIMPLIFY_H
#define VCC_CODEGEN_VIR_SIMPLIFY_H
#include "builder.h"
#include "vir/pass.h"
namespace codegen
{

VPRIV vir::SimplifyHost virbuild_simplify_host(CodegenContext *e);

} // namespace codegen
#endif
