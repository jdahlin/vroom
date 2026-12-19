/*
 * declaration-statement.cpp: [stmt.dcl] Declaration statement.
 *
 *     declaration-statement:
 *         block-declaration
 *
 * [stmt.dcl]/1: "A declaration statement introduces one or more new names
 * into a block".  The block-declaration passes through (its alternatives
 * are [dcl.pre]'s, block_or_function_declaration and the others).
 *
 *     block-declaration:
 *         simple-declaration
 *         asm-declaration
 *         namespace-alias-definition
 *         using-declaration
 *         using-enum-declaration
 *         using-directive
 *         static_assert-declaration
 *         alias-declaration
 *         opaque-enum-declaration
 */
#include "frontend/cplusplus/sema.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/* whether the variable declared at variable is in scope at at: declared
   before it, in its scope or one enclosing it */
bool SemanticAnalysis::in_scope(JumpPoint variable, JumpPoint at) const
{
    if (variable.at >= at.at)
        return false;
    const sema::Scope wanted = variable.scope.value_or(sema::Scope());
    for (sema::Scope s = at.scope.value_or(sema::Scope());; s = s.parent()) {
        if (s == wanted)
            return true;
        if (s.is_global())
            return false;
    }
}

/*
 * [stmt.dcl]/3: "It is possible to transfer into a block, but not in a way
 * that bypasses declarations with initialization (including ones in
 * conditions and init-statements).  A program that jumps from a point where
 * a variable with automatic storage duration is not in scope to a point
 * where it is in scope is ill-formed unless the variable has vacuous
 * initialization".  The variables analysis has types for have vacuous
 * initialization exactly when they have no initializer.
 */
bool SemanticAnalysis::jump_bypasses(JumpPoint from, JumpPoint to) const
{
    for (const JumpPoint &v : function_state.initialized)
        if (in_scope(v, to) && !in_scope(v, from))
            return true;
    return false;
}

} // namespace cplusplus
