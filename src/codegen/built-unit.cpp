/*
 * built-unit.cpp: code generation for a unit that another front end built
 * (frontend/c/ast-builder.h): the C++ and the Rust front end's entries
 * (codegen/emit.h).
 */
#include "codegen-internal.h"
#include "codegen/gen.h"
#include "frontend/c/ast-builder.h"

namespace codegen
{

int codegen_built_unit_emit(cc::Context *c)
{
    if (setjmp(c->bail))
        return c->errors + 1;
    if (c->o->emit && !c->errors)
        cc::ast_builder_unit_symbols_build(c);
    if (c->o->emit && !c->errors)
        c->errors += ::codegen_unit_emit(c, c->o);
    return c->errors;
}

void codegen_built_unit_close(cc::Context *c)
{
    gen::PrebuiltFunctions::destroy(c->prebuilt_functions);
    cc::ast_builder_close(c);
}

gen::PrebuiltFunctions *codegen_prebuilt_functions(cc::Context *c,
                                                   vir::Target target)
{
    if (!c->prebuilt_functions)
        c->prebuilt_functions = gen::PrebuiltFunctions::create(target);
    return c->prebuilt_functions;
}

} // namespace codegen
