/*
 * declaration-statement.cpp: [stmt.dcl] Declaration statement.
 *
 *     declaration-statement:
 *         block-declaration
 */
#include "statements.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

/* [stmt.dcl]/1: "A declaration statement introduces one or more new names
   into a block": the simple-declaration's rules, in the block scope; the
   statement holds the variables it declares, the other entities are the
   block's alone */
Analysed<Statement>
StatementRules::declaration_statement(syntax::SimpleDeclaration written)
{
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    DeclarationRules declarations(context);
    if (Checked declared = declarations.simple_declaration(written); !declared)
        return declared.failure();
    OwnedArray<Variable> declared;
    for (Declaration member : block.members_after(before))
        if (auto variable = member.as_variable())
            declared.append(*variable);
    return context.declaration_statement(context.location(written), declared);
}

} // namespace cplusplus::sema2
