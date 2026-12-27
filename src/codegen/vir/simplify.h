/* What the simplifier on VIR (vir/pass/simplify.cpp) asks the compiler (simplify.cpp). */
#ifndef VCC_CODEGEN_VIR_SIMPLIFY_H
#define VCC_CODEGEN_VIR_SIMPLIFY_H
#include "builder.h"
#include "vir/pass.h"
namespace codegen
{

/* vir::PassContext::symbol_size, of a cc::Unit */
VPRIV uint64_t virbuild_symbol_size(const void *data, uint32_t ref);
VPRIV vir::SimplifyHost virbuild_simplify_host(CodegenContext *e);

} // namespace codegen
#endif
