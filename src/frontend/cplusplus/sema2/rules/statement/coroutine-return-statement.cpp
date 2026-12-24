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
    Optional<Expression> operand;
    if (SyntaxElement written = syntax::co_returned_operand(statement)) {
        auto value = InitializationRules(context).clause(written);
        if (!value)
            return value.failure();
        operand = *value;
    }
    if (context.coroutine.templated)
        return new (context)
            ReturnNode(at, suspend(CoroutineKeyword::Return, operand));
    auto returned = return_value(operand);
    if (!returned)
        return returned.failure();
    return new (context) ReturnNode(at, *returned);
}

Analysed<Expression> CoroutineRules::return_value(Optional<Expression> operand)
{
    ScratchFrame<Expression> arguments(context.scratch);
    Optional<Expression> discarded;
    if (operand) {
        if (operand->type().is_void() &&
            operand->kind() != ExpressionKind::BracedList)
            discarded = *operand;
        /* (an xvalue without a second resolution as an lvalue,
           [impl.clang]: P2266R3's) */
        else if (InitializationRules::is_implicitly_movable(*operand))
            arguments.append(new (context) XvalueOf(*operand));
        else
            arguments.append(*operand);
    }
    const char *member = "return_value";
    if (arguments.empty())
        member = "return_void";
    auto called = required_call(promise_object(), member, arguments,
                                "stmt.return.coroutine");
    if (!called)
        return called.failure();
    if (discarded)
        return new (context) CommaResult(at, *discarded, *called);
    return *called;
}

} // namespace cplusplus::sema2
