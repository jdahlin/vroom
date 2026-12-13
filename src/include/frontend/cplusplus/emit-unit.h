#ifndef VCC_FRONTEND_CPLUSPLUS_EMIT_UNIT_H
#define VCC_FRONTEND_CPLUSPLUS_EMIT_UNIT_H
/*
 * lower.h: the semantic tree of a translation unit as the AST C's code
 * generator reads (frontend/c/ast-builder.h; doc/PLAN-cxx-sema.md S1d).
 */
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/lowering-failure.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* whether every declaration of the translation unit is well-formed; false,
   and why (as emit_translation_unit gives it), at the first that is not */
bool analysis_complete(const SemanticAnalysis &analysis, LoweringFailure &why);

/* every function and variable of a translation unit whose declarations are
   all well-formed, added to c (ast_builder_open) with its definition;
   false, and why, at the first construct not lowered.  main_path is the
   main source file's path, which names the function that runs the
   dynamic initializations.  With rtti ([abi:rtti], -frtti) the type_info
   objects of classes and the virtual tables' pointers to them are made.
   With inlines_hidden (-fvisibility-inlines-hidden) inline functions are
   hidden; default_visibility (-fvisibility=, STV_*) is what no visibility
   attribute decides */
bool emit_translation_unit(SemanticAnalysis &analysis, TokenStream &tokens,
                           cc::Context *c, int target, LoweringFailure &why,
                           const char *main_path = "", bool rtti = false,
                           bool inlines_hidden = false,
                           int default_visibility = 0);

} // namespace cplusplus

#endif
