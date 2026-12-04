/*
 * locals.c: which locals may live in registers, and the choice of the most used ones, without
 * another walk of the AST.
 *
 * em_local_eligible lists the reasons a local must stay in memory (address taken, volatile, atomic, a
 * VLA, a cleanup, static or extern, a register variable bound to an asm name).  em_select_locals
 * takes the prepass's weighted reference counts (E->lspan, the per-symbol weights) and picks at most
 * `max` candidates that the target accepts (target_ok); equal weights keep symbol order, so the
 * choice is deterministic.  The caller owns the candidate array.  Used by arm64's function
 * generator, x86-64's locals pass, wasm and VIR's memory lowering.
 */
#include "../codegen-internal.h"
#include "common/span.h"

/* Target-independent reasons a local must retain an addressable memory object. */
VPRIV bool em_local_eligible(codegen_context *e, uint32_t s)
{
    cc::Context *c = e->compile_context;
    const cc::sym *y = &c->syms[s];
    const attrs *a = codegen_symbol_attributes(c, s);
    cc::ast_qualified_type t = y->ty;

    return codegen_symbol_is_local_variable(c, s) &&
           y->sc != cc::AST_STORAGE_STATIC && y->sc != cc::AST_STORAGE_EXTERN &&
           !e->unit->local_needs_memory[s] &&
           !(y->flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) &&
           !(AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) &&
           !(T(c, t)->flags &
             (cc::AST_TYPE_FLAG_VLA | cc::AST_TYPE_FLAG_ATOMIC)) &&
           !a->cleanup && !(y->sc == cc::AST_STORAGE_REGISTER && a->asmname);
}
