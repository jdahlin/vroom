/*
 * division-unsigned-constant.cpp: each instantiation's entry to the templates of division-unsigned-constant.h, with its
 * own target (target.h).
 */
#include "walk.h"
#include "division-unsigned-constant.h"

VPRIV bool walk_division_unsigned_constant_check(codegen_context *e,
                                                 codegen_value a,
                                                 const em_udivconst_recipe *r)
{
    return walker_divide_unsigned_constant_check<WALK_LOWER(walk_target)>(e, a,
                                                                          r);
}

VPRIV codegen_value walk_division_unsigned_constant_emit(
    codegen_context *e, ast_qualified_type ty, codegen_value a,
    const em_udivconst_recipe *r)
{
    return walker_divide_unsigned_constant<WALK_LOWER(walk_target)>(e, ty, a,
                                                                    r);
}
