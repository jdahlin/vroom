/*
 * division-signed-power-of-two.cpp: each instantiation's entry to the template
 * of division-signed-power-of-two.h, with its own target (target.h).
 */
#include "walk.h"
#include "division-signed-power-of-two.h"

VPRIV codegen_value walk_division_signed_power_of_two_emit(
    codegen_context *e, ast_qualified_type t, codegen_value a,
    const em_sdivpow2_recipe *r)
{
    return walker_divide_signed_power_of_two<WALK_LOWER(walk_target)>(e, t, a,
                                                                      r);
}
