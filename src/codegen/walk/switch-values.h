/*
 * switch-values.h: the walker's adapter for the result-table switch: emit a switch that only
 * produces constants as a table lookup when opt/switch-values.c has proved it.
 *
 * walk_switch_values_emit returns false, and the caller emits the switch normally, unless -O1 or more, a
 * real (not dry) function body without cleanups and not inside an inlined copy, not Darwin, and at
 * least three free temporaries.  The eligibility itself is the shared proof's, in
 * em_switch_values_plan.
 */
#ifndef VCC_CODEGEN_WALK_SWITCH_VALUES_H
#define VCC_CODEGEN_WALK_SWITCH_VALUES_H

#include "common/literal.h"
namespace codegen
{

template <class Target>
static bool walker_switch_values(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;
    if (!e->unit->options->opt || e->unit->cleanups_disabled ||
        e->dry_run_depth || state->inline_call || !state->cleanups.empty() ||
        target_is_darwin(c) || Target::op_nfree(e) < 3)
        return false;
    EmSwitchValuesRecipe p{};
    if (!em_switch_values_plan(c, n, &p) || !em_switch_values_queue(e, n, &p))
        return false;
    CodegenValue v = walk_value_emit_t<Target>(e, ast_node(c, n)->a);
    int r = walk_value_to_register_t<Target>(e, &v), w = p.selector_bits / 8;
    if (p.lo)
        v = Target::op_bin(e, lex::LexTokenMinus, w, false, v,
                           codegen_value_constant(p.lo));
    r = v.register_number;
    uint32_t fallback = walk_label_new_t<Target>(e),
             done = walk_label_new_t<Target>(e);
    Target::op_cmpbr(e, lex::LexTokenGreater, w, false, v,
                     codegen_value_constant(p.slots - 1), fallback);
    Target::op_tkeep(e, r);
    if (w == 4)
        Target::op_ext(e, r, 4, false);
    unsigned shift = 0;
    if (p.element_bytes == 8)
        shift = 3;
    else if (p.element_bytes == 4)
        shift = 2;
    else if (p.element_bytes == 2)
        shift = 1;
    if (shift)
        v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                           codegen_value_constant(shift));
    CodegenLvalue table = {.kind = CodegenLvalueSymbol,
                           .align = p.element_bytes,
                           .reference =
                               reference_make(CodegenReferenceTable, n)};
    int base = Target::op_laddr(e, &table);
    v = Target::op_bin(e, lex::LexTokenPlus, 8, false, v,
                       VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                                   .register_number = (uint8_t)base));
    CodegenLvalue at = {.kind = CodegenLvalueRegister,
                        .register_number = v.register_number,
                        .align = p.element_bytes};
    Target::op_load(e, v.register_number, &at, p.element_bytes,
                    walk_type_is_signed_t<Target>(c, p.ty));
    r = v.register_number;
    Target::op_jump(e, done);
    walk_label_place_t<Target>(e, fallback);
    CodegenValue d = codegen_value_constant(p.fallback);
    int dr = Target::op_toreg(e, &d);
    Target::op_mov(e, r, dr);
    Target::op_tfree(e, dr);
    walk_label_place_t<Target>(e, done);
    if (p.is_return) {
        Target::op_ret(e, &v, state->return_type, state->return_label);
        e->is_reachable = false;
    } else {
        CodegenLvalue dest = walk_lvalue_emit_t<Target>(e, p.destination);
        walk_lvalue_store_t<Target>(e, &dest, p.ty, &v);
        walk_value_free_t<Target>(e, &v);
        if (dest.kind == CodegenLvalueRegister)
            Target::op_tfree(e, dest.register_number);
    }
    return true;
}

} // namespace codegen
#endif
