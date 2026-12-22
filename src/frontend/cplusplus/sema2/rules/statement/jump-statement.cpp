/*
 * jump-statement.cpp: [stmt.jump] Jump statements.
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 */
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

Analysed<Statement> StatementRules::jump_statement(syntax::Jump written)
{
    switch (syntax::jump_keyword(written)) {
    case StandardKeyword::Return:
        return return_statement(written);
    case StandardKeyword::Break:
        return break_or_continue(written, true);
    case StandardKeyword::Continue:
        return break_or_continue(written, false);
    case StandardKeyword::Goto:
        return context.not_yet(written, "stmt.goto", "goto");
    default:
        return context.not_yet(written, "stmt.jump", "this jump statement");
    }
}

/* [stmt.return]/2: "The expr-or-braced-init-list of a return statement is
   called its operand. ... the return statement initializes the returned
   object by copy-initialization ([dcl.init]) from the operand." */
Analysed<Statement> StatementRules::return_statement(syntax::Jump written)
{
    Location at = context.location(written);
    Type returns = *context.enclosing_return_type();
    SyntaxElement operand = syntax::return_operand(written);
    /* [except.handle]/13 */
    if (context.nesting.constructor_handler)
        return context.ill_formed(at, "except.handle",
                                  "return in the catch of a function try "
                                  "block of a constructor is illegal");

    /* "A return statement with no operand shall be used only in a function
       whose return type is cv void, a constructor, or a destructor." */
    if (!operand) {
        if (Checked checked = deduce_void_return(at); !checked)
            return checked.failure();
        returns = *context.enclosing_return_type();
        if (returns.contains_placeholder())
            return new (context) ReturnNode(at, none_value);
    }
    if (!operand && returns.is_void())
        return new (context) ReturnNode(at, none_value);
    if (!operand)
        return context.ill_formed(at, "stmt.return",
                                  "a return statement without an operand "
                                  "in a function that does not return void");
    bool braced = false;
    if (!operand.is_token())
        InitializerClause(operand).visit(Overloaded{
            [&](InitializerClause) {},
            [&](BracedInitList) { braced = true; },
        });
    if (braced)
        return context.not_yet(operand, "dcl.init.list",
                               "a braced-init-list operand");

    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto value = expressions.expression(operand);
    if (!value)
        return value.failure();
    auto returned = return_value(at, *value);
    if (!returned)
        return returned.failure();
    if (context.binary_count() != binaries && !value->is_type_dependent())
        InitializationRules(
            context, {.kind = InitializedEntity::Kind::Return, .written = {}})
            .check_full_expression(*returned->operand());
    return returned;
}

} // namespace cplusplus::sema2
