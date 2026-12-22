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
#include "../declaration/declarations.h"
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
        return goto_statement(written);
    default:
        return context.not_yet(written, "stmt.jump", "this jump statement");
    }
}

/* [class.copy.elision]/3: whether the operand names a variable that might
   be "an implicitly movable entity" */
static bool returned_variable(Expression operand)
{
    if (operand.kind() != ExpressionKind::Name || !operand.declaration())
        return false;
    auto v = operand.declaration()->as_variable();
    return v && v->storage_duration() == StorageDuration::Automatic;
}

/* [stmt.return]/2: "The expr-or-braced-init-list of a return statement is
   called its operand." */
Analysed<Statement> StatementRules::return_statement(syntax::Jump written)
{
    SyntaxElement operand = syntax::return_operand(written);
    uint32_t binaries = context.binary_count();
    Optional<Expression> value;
    if (operand) {
        auto analysed = InitializationRules(context).clause(operand);
        if (!analysed)
            return analysed.failure();
        value = *analysed;
    }
    return returned(context.location(written), value,
                    context.binary_count() != binaries);
}

/* the return statement of `value`, its operand analysed: written, or
   instantiated from a template's (whose return type was a placeholder) */
Analysed<Statement>
StatementRules::returned(Location at, Optional<Expression> value, bool checked)
{
    Type returns = *context.enclosing_return_type();
    auto f = context.enclosing_function();
    if (f && f->declared_return_type().has_placeholder()) {
        /* [dcl.spec.auto]/12: "Return type deduction for a templated entity
           that is a function or function template with a placeholder in its
           declared type occurs when the definition is instantiated even if
           the function body contains a return statement with a
           non-type-dependent operand." */
        if (f->is_templated() || context.nesting.discarded) {
            if (value && value->kind() == ExpressionKind::BracedList)
                return context.ill_formed(value->where(),
                                          "dcl.type.auto.deduct",
                                          "cannot deduce return type from "
                                          "initializer list");
            return new (context) ReturnNode(at, value);
        }
        auto deduced = DeclarationRules(context).deduce_return(*f, at, value);
        if (!deduced)
            return deduced.failure();
        returns = *deduced;
    }
    /* "A return statement with no operand shall be used only in a function
       whose return type is cv void, a constructor, or a destructor." */
    if (!value && returns.is_void())
        return new (context) ReturnNode(at, none_value);
    if (!value)
        return context.ill_formed(at, "stmt.return",
                                  "a return statement without an operand "
                                  "in a function that does not return void");
    if (value->kind() == ExpressionKind::BracedList && returns.is_void())
        return context.ill_formed(at, "stmt.return",
                                  "void function must not return a value");
    /* "A return statement with an operand of type void shall be used only
       in a function whose return type is cv void." */
    if (value->type().is_void() &&
        value->kind() != ExpressionKind::BracedList) {
        if (returns.is_void())
            return new (context) ReturnNode(at, *value);
        return context.ill_formed(value->where(), "stmt.return",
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
    /* [class.copy.elision]/3: "In the following copy-initialization
       contexts, a move operation might be used instead of a copy
       operation": a local or parameter named by the operand, which no
       copy constructor would take (a result of the variable's class: the
       lowering and the evaluator, which know whether the copy is elided) */
    auto c = value->type().as_class();
    auto made = returns.as_class();
    if (returned_variable(*value) &&
        ((c && c->deleting_move_constructor()) ||
         (made && made != c && made->takes_rvalue())))
        return context.not_yet(value->where(), "class.copy.elision",
                               "a returned variable that might be moved");
    /* "the return statement initializes the returned object by
       copy-initialization ([dcl.init]) from the operand." */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Return, .written = {}});
    auto result = initialization.copy_initialize(returns, *value);
    if (!result)
        return result.failure();
    if (checked)
        initialization.check_full_expression(*result);
    return new (context) ReturnNode(at, *result);
}

} // namespace cplusplus::sema2
