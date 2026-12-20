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
    DeclarationIndex first = context.next_declaration();
    uint32_t errors = context.errors();
    DeclarationRules declarations(context);
    declarations.simple_declaration(written);
    if (context.errors() != errors)
        return none_value;
    OwnedArray<Variable> declared;
    for (Declaration member : block)
        if (!(member.index() < first))
            if (auto variable = member.as_variable())
                declared.append(*variable);
    return context.declaration_statement(context.location(written), declared);
}

} // namespace cplusplus::sema2
