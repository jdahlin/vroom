/*
 * coroutine-return-statement.cpp: [stmt.return.coroutine] The co_return
 * statement:
 *
 *     coroutine-return-statement:
 *         co_return expr-or-braced-init-list_opt ;
 */
#include "../declaration/coroutine-definition.h"

#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [class.copy.elision]/3: an implicitly movable entity, an xvalue here
   without a second resolution as an lvalue ([impl.clang]: P2266R3's) */
static bool implicitly_movable(Expression operand)
{
    if (operand.kind() != ExpressionKind::Name)
        return false;
    auto variable = operand.named().as_variable();
    if (!variable || variable->storage_duration() == StorageDuration::Static)
        return false;
    auto reference = variable->type().as_reference();
    return !operand.type().is_volatile() &&
           !(reference && reference->is_lvalue());
}

/* /2: "Let p be an lvalue naming the coroutine promise object
   ([dcl.fct.def.coroutine]).  A co_return statement is equivalent to: { S;
   goto final-suspend; }"; S is p.return_value(expr-or-braced-init-list) for
   an operand "a braced-init-list or an expression of non-void type",
   otherwise { expression_opt ; p.return_void(); }.  Kept as a return
   statement whose operand is S */
Analysed<Statement> CoroutineRules::returned(CoroutineReturnStatement statement)
{
    keyword = "co_return";
    if (Checked started = start(); !started)
        return started.failure();
    ScratchFrame<Expression> arguments(context.scratch);
    Optional<Expression> discarded;
    if (SyntaxElement operand = syntax::co_returned_operand(statement)) {
        auto value = InitializationRules(context).clause(operand);
        if (!value)
            return value.failure();
        if (value->type().is_void() &&
            value->kind() != ExpressionKind::BracedList)
            discarded = *value;
        else if (implicitly_movable(*value))
            arguments.append(new (context) XvalueOf(*value));
        else
            arguments.append(*value);
    }
    const char *member = "return_value";
    if (arguments.empty())
        member = "return_void";
    auto called = required_call(promise_object(), member, arguments,
                                "stmt.return.coroutine");
    if (!called)
        return called.failure();
    Expression value = *called;
    if (discarded)
        value = new (context) CommaResult(at, *discarded, value);
    return new (context) ReturnNode(at, value);
}

} // namespace cplusplus::sema2
