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

    /* "A return statement with no operand shall be used only in a function
       whose return type is cv void, a constructor, or a destructor." */
    if (!operand && returns.is_void())
        return new (context) ReturnNode(at, none_value);
    if (!operand)
        return context.ill_formed(at, "stmt.return",
                                  "a return statement without an operand "
                                  "in a function that does not return void");
    uint32_t binaries = context.binary_count();
    auto value = InitializationRules(context).clause(operand);
    if (!value)
        return value.failure();
    if (value->kind() == ExpressionKind::BracedList && returns.is_void())
        return context.ill_formed(at, "stmt.return",
                                  "void function must not return a value");
    /* "A return statement with an operand of type void shall be used only
       in a function whose return type is cv void." */
    if (value->type().is_void() &&
        value->kind() != ExpressionKind::BracedList) {
        if (returns.is_void())
            return new (context) ReturnNode(at, *value);
        return context.ill_formed(operand, "stmt.return",
                                  "a return statement with an operand of "
                                  "type void in a function that does not "
                                  "return void");
    }
    /* "A return statement with any other operand shall be used only in a
       function whose return type is not cv void" */
    if (returns.is_void())
        return context.ill_formed(at, "stmt.return",
                                  "a return statement with an operand in a "
                                  "function that returns void");
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Return, .written = {}});
    auto result = initialization.copy_initialize(returns, *value);
    if (!result)
        return result.failure();
    if (context.binary_count() != binaries)
        initialization.check_full_expression(*result);
    return new (context) ReturnNode(at, *result);
}

} // namespace cplusplus::sema2
