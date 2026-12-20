/*
 * declaration.cpp: [dcl.pre] Preamble.
 *
 *     declaration:
 *         name-declaration
 *         special-declaration
 *     name-declaration:
 *         block-declaration  nodeclspec-function-declaration
 *         function-definition  template-declaration  deduction-guide
 *         linkage-specification  namespace-definition
 *         empty-declaration  attribute-declaration  module-import-declaration
 */
#include "declaration.h"

namespace cplusplus::sema2
{

void analyse_declaration(Diagnostics &diagnostics, Declaration syntax)
{
    SyntaxRef d(syntax.index());
    /* [dcl.pre]/7: "An empty-declaration has no effect." */
    if (EmptyDeclaration::accepts(d.kind()))
        return;
    diagnostics.not_yet(d, syntax_kind_subclause(d.kind()),
                        syntax_kind_name(d.kind()));
}

} // namespace cplusplus::sema2
