/*
 * declaration.h: the rules of [dcl] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/diagnostics.h"

namespace cplusplus::sema2
{

/* [dcl.pre]: a declaration of a declaration-seq */
void analyse_declaration(Diagnostics &diagnostics, Declaration syntax);

} // namespace cplusplus::sema2
