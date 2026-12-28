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
/* the function's calls that write nothing are marked `pure` or `const` */
VPRIV void virbuild_calls_note_purity(CodegenContext *e);
/* reference is an object whose data never change and are known here */
VPRIV bool virbuild_is_constant_object(const cc::Unit *c, uint32_t reference);
VPRIV bool virbuild_has_known_data(const CodegenContext *e, uint32_t reference);

} // namespace codegen
#endif
