/*
 * local-variables.c: the emitter's per-symbol binding table (binding) and the one definition of
 * "this symbol is a local variable" (codegen_symbol_is_local_variable).
 *
 * codegen_symbol_is_local_variable is true for automatic and register variables, parameters, and block-scope symbols with
 * no storage class that are not marked global; a static or extern local is not one, because it lives
 * in the data section.  Every backend and optimizer asks it, so a change here changes what gets a
 * register or a frame slot everywhere.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool codegen_symbol_is_local_variable(cc::Unit *c, uint32_t s)
{
    const cc::Sym *y = &c->syms[s];

    return y->kind == cc::AstSymbolKind::Variable && y->depth > 0 &&
           (y->sc == cc::AstStorageClass::Auto ||
            y->sc == cc::AstStorageClass::Register ||
            (y->flags & cc::AstSymbolFlagParameter) ||
            (y->sc == cc::AstStorageClass::None &&
             !(y->flags & cc::AstSymbolFlagGlobal)));
}
} // namespace codegen

} // extern "C++"
