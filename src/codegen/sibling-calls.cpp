/*
 * sibling-calls.cpp: whether a function's calls in tail position may be jumps, as for the attributes and options of
 * both sides; what the call and its arguments have to be is the lowerings' (codegen/vir/lowering-driver.cpp).
 */
module;

#include <stdint.h>
#include "common/attributes.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* the caller's options and attributes allow sibling calls */
bool em_tail_caller_ok(CodegenContext *e, uint32_t fn)
{
    return e->unit->options->opt && e->unit->options->sibling_calls >= 0 &&
           !e->unit->options->instrument &&
           !codegen_symbol_attributes(e->compile_context, fn)->interrupt &&
           codegen_symbol_attributes(e->compile_context, fn)->preserve ==
               AstPreserve::Nothing &&
           !(codegen_symbol_attributes(e->compile_context, fn)->flags &
             (CcAttributeFlagTailDisable | CcAttributeFlagTailReturnsTwice |
              CcAttributeFlagOptnone));
}

/* function s may be a sibling call's target (as for its attributes) */
bool em_tail_target_ok(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *target = &c->syms[s];

    if (target->kind != cc::AstSymbolKind::Function ||
        (target->flags & cc::AstSymbolFlagNoreturn) ||
        codegen_symbol_attributes(c, s)->error_fn ||
        codegen_symbol_attributes(c, s)->ifunc ||
        codegen_symbol_attributes(c, s)->interrupt ||
        (codegen_symbol_attributes(c, s)->flags &
         (CcAttributeFlagTailReturnsTwice | CcAttributeFlagTailNotCalled)))
        return false;
    return !em_tail_returns_twice(e, s);
}

/* s returns twice: such a function keeps the frame it was called from */
bool em_tail_returns_twice(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *target = &c->syms[s];

    if (target->kind != cc::AstSymbolKind::Function)
        return false;
    return (codegen_symbol_attributes(c, s)->flags &
            CcAttributeFlagTailReturnsTwice) ||
           codegen_name_returns_twice(target->name);
}
} // namespace codegen

} // extern "C++"
