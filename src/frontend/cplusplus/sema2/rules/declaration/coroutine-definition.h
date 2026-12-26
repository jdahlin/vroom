/*
 * coroutine-definition.h: [dcl.fct.def.coroutine] what makes the function
 * being analysed a coroutine, and what co_await, co_yield and co_return
 * call ([expr.await], [expr.yield], [stmt.return.coroutine]).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class CoroutineRules
{
  public:
    /* `written`: the co_await, co_yield or co_return */
    CoroutineRules(Context &context, SyntaxElement written)
        : context(context), at(context.location(written))
    {
    }
    /* ... instantiated from a template's at `at` */
    CoroutineRules(Context &context, Location at) : context(context), at(at)
    {
    }
    /* ... where the template wrote it ([temp.dep.candidate]) */
    CoroutineRules(Context &context, Location at, LookupPoint written)
        : context(context), at(at), template_wrote(written)
    {
    }
    Analysed<Expression> await(AwaitExpression expression);
    Analysed<Expression> yield(YieldExpression expression);
    Analysed<Statement> returned(CoroutineReturnStatement statement);
    /* [temp.res]/8: the keyword's operand (none of `co_return;`) in an
       instantiation: a co_return's is the operand of its ReturnNode */
    Analysed<Expression> instantiated(CoroutineKeyword which,
                                      Optional<Expression> operand);
    /* [ext:clang_for_co_await]: the statement at `written` awaits, and what
       it awaits: `co_await operand` (in no template) */
    Checked awaiting();
    Analysed<Expression> await_value(Expression operand);
    /* what no coroutine's body has, and what is called around it (/5), once
       it is analysed (`analysed`: without an error) */
    static Checked finish(Context &context, Function function, bool analysed);
    /* ... and once a specialization's is */
    static Checked wrapper(Context &context, Function function);

  private:
    /* the keyword analysed, as clang's messages quote it */
    const char *keyword = "co_await";
    /* the keyword's operand in a template, made again by each instantiation */
    Analysed<Expression> suspend(CoroutineKeyword which,
                                 Optional<Expression> operand);
    /* the keyword with its operand, in no template */
    Analysed<Expression> resolved(CoroutineKeyword which,
                                  Optional<Expression> operand);
    Analysed<Expression> yield_value(Expression value);
    Analysed<Expression> return_value(Optional<Expression> operand);
    /* [expr.await]/2 */
    Checked suspension_context();
    /* [dcl.fct.def.coroutine]: the function made a coroutine by its first
       keyword */
    Checked start();
    Checked make(Function function);
    Checked suspend_points(Function function);
    /* CoroutineParts, but for what start() made */
    Checked parts(Function function);
    /* whether the promise type waits for an instantiation */
    static bool has_dependent_promise(Function function);
    Checked allowed(Function function);
    Analysed<Class> promise_type(Function function);
    Analysed<Class> handle_type();
    Analysed<Expression> promise_constructed(Function function, Class promise);
    /* CoroutineParts' */
    struct Allocation {
        Optional<Expression> allocated;
        Optional<Function> released;
        UsualParameters released_by;
        Optional<Statement> not_allocated;
    };
    Checked allocation(Class promise, Allocation *out);
    Checked storage_function(Class promise, bool delete_,
                             const ScratchFrame<Expression> &first,
                             const ScratchFrame<Expression> &second,
                             Optional<Function> *chosen);
    bool nothrow_allocation_declared();
    void note_keyword();
    Location definition(Function function) const;
    Checked final_suspend_throws(Function function, Expression awaited);

    /* the declaration of `name` in namespace std, a class template */
    Analysed<Optional<Declaration>> library_declaration(const char *name);
    Analysed<Optional<Template>> library_template(const char *name);
    /* the lvalues p1 ... pn of /4 */
    void parameter_values(Function function, ScratchFrame<Expression> *out);
    /* p, an lvalue naming the promise object, of the class P */
    Expression promise_object();
    /* object.name(arguments); none: the class has no such member */
    Analysed<Optional<Expression>>
    member_call(Expression object, const char *name,
                const ScratchFrame<Expression> &arguments);
    Analysed<Expression>
    required_call(Expression object, const char *name,
                  const ScratchFrame<Expression> &arguments,
                  const char *subclause);
    /* [expr.await]/3-/4: the await-expression of a */
    Analysed<Expression> awaited(Expression a);
    /* ... the operator co_await function it calls; none: a itself */
    Analysed<Optional<Expression>> operator_co_await(Expression a);

    Context &context;
    Location at;
    Optional<LookupPoint> template_wrote;
};

} // namespace cplusplus::sema2
