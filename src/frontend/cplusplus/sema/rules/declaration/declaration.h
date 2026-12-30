/*
 * declaration.h: the rules of [dcl] (doc/PLAN-sema.md).
 */
#pragma once

namespace cplusplus::sema
{

/* [dcl.pre]: a declaration of a declaration-seq */
void analyse_declaration(Diagnostics &diagnostics, Declaration syntax);

} // namespace cplusplus::sema
