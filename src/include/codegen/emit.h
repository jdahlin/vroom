#ifndef VCC_EMIT_H
#define VCC_EMIT_H
/*
 * vcc code generator: arm64 code straight from frontend/cplusplus/c/'s AST (no IR).
 * See codegen/internal.cppm.  cc::translation_unit_run() is given
 * codegen_unit_emit and calls it when cc::Options::emit is set; a front end that builds the AST itself
 * (frontend/cplusplus/c/ast-builder.h) calls the codegen_built_unit functions (codegen/built-unit.cpp).
 */
#include "frontend/cplusplus/c/cc.h"
#include <stdint.h>

namespace vir
{
enum class Target : uint32_t;
} // namespace vir

/* generate the TU; returns the number of errors */
int codegen_unit_emit(cc::Unit *c, const cc::Options *o);

namespace codegen
{
namespace gen
{
class PrebuiltFunctions;
} // namespace gen

/* generate code for a unit opened with ast_builder_open, whose symbols are all made (as its options' emit
   says); returns the number of errors */
int codegen_built_unit_emit(cc::Unit *c);
/* the unit and its prebuilt functions as bytes, appended to out, before it is emitted; and read into a unit just
   opened with the same options: null, or what is wrong (the unit is then only good to be closed) */
void codegen_built_unit_write(cc::Unit *c, common::Buffer *out);
const char *codegen_built_unit_read(cc::Unit *c, const char *bytes, size_t n);
/* -fvir-reread: c written, closed, and read into another unit, which is returned; otherwise c */
cc::Unit *codegen_built_unit_reread(cc::Unit *c);
/* the unit and its prebuilt functions freed */
void codegen_built_unit_close(cc::Unit *c);
bool hack_symbol_is_root(cc::Unit *c, uint32_t s);
bool hack_symbol_runs_at_start(cc::Unit *c, uint32_t s);
/* the functions built as VIR in place of their symbols' bodies, made at the first call */
gen::PrebuiltFunctions *codegen_prebuilt_functions(cc::Unit *c,
                                                   vir::Target target);
/* the reference to the address of label l (&&label) */
uint32_t codegen_label_reference(uint32_t l);
} // namespace codegen

#endif
