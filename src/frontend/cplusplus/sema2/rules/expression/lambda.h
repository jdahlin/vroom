/*
 * lambda.h: the rules of [expr.prim.lambda] (doc/PLAN-sema2.md):
 * lambda-expression.cpp the expression and its closure type's function call
 * operator, lambda-capture.cpp its captures and the names in its body,
 * closure-type.cpp its closure type in a template's instantiation.
 */
#pragma once

#include "expressions.h"
#include "../declaration/declarations.h"
#include "../../model/closure.h"
#include "../../syntax/lambda-expression.h"

namespace cplusplus::sema2
{

class Substitution;

class LambdaRules
{
  public:
    using LambdaBody = Context::LambdaBody;
    explicit LambdaRules(Context &context) : context(context)
    {
    }
    /* [expr.prim.lambda]/1 */
    Analysed<Expression> expression(LambdaExpression written);
    /* [expr.prim.lambda.capture]/11: the name of `entity`, a variable or an
       enclosing closure's init-capture, in the body of a lambda-expression:
       the member that captures it, when it is an enclosing scope's */
    Analysed<Expression> named(Location at, Declaration entity);
    /* `this` where analysis is (none: there is none) */
    Analysed<Optional<Expression>> this_pointer(Location at);
    /* the closure object a call operator's body is called on */
    static Expression closure_object(Context &context, Location at,
                                     const LambdaBody &lambda);
    /* what a closure type's object is initialized with: the values its
       captures' members have */
    Expression made(Location at, Closure closure,
                    const ScratchFrame<Expression> &values);
    /* [expr.prim.lambda.closure]/7: the closure object `e` converted by its
       conversion function to pointer to function, `target` that type (of
       a generic lambda, whose operator's arguments are deduced from it;
       none: `e` has no such conversion) */
    Analysed<Optional<Expression>> function_pointer(Expression e,
                                                    Optional<Type> target);
    /* ... of an operand of a built-in operator; another `e` itself */
    Analysed<Expression> operand(Expression e);
    /* a capture's member's type and its initial value */
    struct Captured {
        Type type;
        Expression value;
    };
    Analysed<Captured> by_copy(Location at, Type declared, Expression value,
                               bool in_template);
    Analysed<Captured> by_reference(Location at, Expression value,
                                    bool in_template);
    /* an init-capture's */
    Analysed<Captured> initialized(Location at, Type type, Expression value);
    /* the type `entity` is declared of */
    static Type declared_type(Declaration entity);
    /* [temp.inst]: the lambda-expression of the closure type `from`, of a
       template, in the instantiation `substitution` (closure-type.cpp) */
    Analysed<Expression> instantiated(Location at, Closure from,
                                      Substitution &substitution);
    /* the body of `call`, instantiated, when it is a closure type's
       operator() */
    static Optional<LambdaBody> instantiated_body(Function call,
                                                  Optional<LambdaBody &> outer);

  private:
    Analysed<Function> invoker(Closure closure, Function call);
    Function conversion(Closure closure, Function call, Function invoker);
    Checked captures(LambdaIntroducer written, LambdaBody &lambda);
    Checked explicit_capture(const syntax::CaptureParts &parts,
                             LambdaBody &lambda);
    Checked init_capture(const syntax::CaptureParts &parts, LambdaBody &lambda);
    Checked explicit_this(const syntax::CaptureParts &parts,
                          LambdaBody &lambda);
    /* `entity` or `this` as the function (or lambda) `lambda` is in names
       it */
    Analysed<Expression> outside(Location at, Declaration entity,
                                 const LambdaBody &lambda);
    Analysed<Optional<Expression>> this_outside(Location at,
                                                Optional<LambdaBody &> outer,
                                                Optional<Function> enclosing);
    Analysed<Expression> captured(Location at, Declaration entity,
                                  LambdaBody &lambda);
    Analysed<Optional<Expression>> captured_this(Location at,
                                                 LambdaBody &lambda);
    static Optional<Capture> find(Closure closure,
                                  Optional<Declaration> entity);
    Expression member_of_closure(Location at, const LambdaBody &lambda,
                                 DataMember member);
    Analysed<DataMember> add(Location at, Name name, Captured value,
                             CaptureKind kind, const LambdaBody &lambda);
    bool usable_in_constants(Variable variable, Location at);
    Checked constant_names_captured(LambdaBody &lambda,
                                    ExpressionIndex body_start);
    Checked
    captures_not_shadowed(Closure closure, FunctionParameters list,
                          const ScratchFrame<TemplateParameter> &parameters);
    Checked operator_constraints(LambdaExpression written,
                                 const LambdaBody &lambda,
                                 ScratchFrame<TemplateParameter> &parameters,
                                 TemplateConstraints &constraints);
    Checked body(LambdaExpression written, LambdaBody &lambda, Type returns,
                 FunctionParameters parameters);

    Context &context;
};

} // namespace cplusplus::sema2
