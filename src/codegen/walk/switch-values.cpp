/*
 * switch-values.cpp: each instantiation's entry to the templates of switch-values.h, with its
 * own target (target.h).
 */
#include "walk.h"
#include "switch-values.h"

VPRIV bool walk_switch_values_emit(codegen_context *e, uint32_t n)
{
    return walker_switch_values<WALK_LOWER(walk_target)>(e, n);
}
