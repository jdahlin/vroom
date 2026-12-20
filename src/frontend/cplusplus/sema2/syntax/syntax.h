/*
 * syntax.h: the parse as sema2's rules read it (doc/PLAN-sema2.md).
 *
 * The grammar views of syntax-views.inc under the name `syntax::`, so that a
 * rule says syntax::Statement for what was written and Statement for what
 * it means.  Where the views do not yet tell an alternative's parts apart,
 * a reader below names the production it reads; each moves into the views
 * (syntax.h's SyntaxExtra) as they grow.
 */
#pragma once

#include "frontend/cplusplus/syntax.h"

namespace cplusplus::sema2::syntax
{

using namespace cplusplus;

/*
 * [stmt.jump]/1:
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 *
 * the keyword
 */
inline StandardKeyword jump_keyword(Jump jump)
{
    return jump[0].keyword();
}
/* return's expr-or-braced-init-list, {} without one */
inline SyntaxElement return_operand(Jump jump)
{
    if (jump.size() == 3)
        return jump[1];
    return {};
}

/* [dcl.decl]/4:
 *     noptr-declarator:
 *         noptr-declarator parameters-and-qualifiers
 * its noptr-declarator */
inline SyntaxElement declarator_before_parameters(SuffixedDeclarator d)
{
    return d[0];
}

} // namespace cplusplus::sema2::syntax
