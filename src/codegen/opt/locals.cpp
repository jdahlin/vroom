/*
 * locals.c: which locals may live in registers, and the choice of the most used ones, without
 * another walk of the AST.
 *
 * em_local_eligible lists the reasons a local must stay in memory (address taken, volatile, atomic, a
 * VLA, a cleanup, static or extern, a register variable bound to an asm name).  em_select_locals
 * takes the prepass's weighted reference counts (E->lspan, the per-symbol weights) and picks at most
 * `max` candidates that the target accepts (target_ok); equal weights keep symbol order, so the
 * choice is deterministic.  The caller owns the candidate array.  Used by arm64's function
 * generator, x86-64's locals pass and VIR's memory lowering.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* Target-independent reasons a local must retain an addressable memory object. */
bool em_local_eligible(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *y = &c->syms[s];
    const cc::Attrs *a = codegen_symbol_attributes(c, s);
    cc::AstQualifiedType t = y->ty;

    return codegen_symbol_is_local_variable(c, s) &&
           y->sc != cc::AstStorageClass::Static &&
           y->sc != cc::AstStorageClass::Extern &&
           !e->unit->local_needs_memory[s] &&
           !(y->flags & cc::AstSymbolFlagAddressTaken) &&
           !(cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) &&
           !(ast_type(c, t)->flags &
             (cc::AstTypeFlagVla | cc::AstTypeFlagAtomic)) &&
           !a->cleanup &&
           !(y->sc == cc::AstStorageClass::Register && a->asmname);
}
} // namespace codegen

} // extern "C++"
