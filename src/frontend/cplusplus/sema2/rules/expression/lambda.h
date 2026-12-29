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
    /* [ext:clang_blocks] */
    Analysed<Expression> block(ClangBlockLiteral written);
    /* ... of the closure object `closure`, or a template's LambdaNode */
    Expression block_of(Location at, Expression closure);
    /* [expr.prim.lambda.capture]/11: the name of `entity`, a variable or an
       enclosing closure's init-capture, in the body of a lambda-expression:
       the member that captures it, when it is an enclosing scope's */
    Analysed<Expression> named(Location at, Declaration entity);
    static bool const_copy(Declaration entity, LambdaBody &innermost);
    static Optional<Variable> static_referent(Variable reference);
    /* [expr.prim.lambda.capture]/7.3: a call, in a generic lambda's body,
       of the functions `found` that one of its parameters leaves to the
       instantiation: a non-static member among them captures the object */
    Checked
    dependent_member_call(Location at, const LookupResult &found,
                          Expression call,
                          const ScratchFrame<Expression> &arguments,
                          CheckedSpan<const TemplateArgument> given = {});
    /* `this` where analysis is (none: there is none) */
    Analysed<Optional<Expression>> this_pointer(Location at);
    /* the closure type's `member` of the object a call operator's body is
       called on */
    Expression member_of_closure(Location at, const LambdaBody &lambda,
                                 DataMember member);
    /* what a closure type's object is initialized with: the values its
       captures' members have */
    Expression made(Location at, Closure closure,
                    const ScratchFrame<Expression> &values);
    /* [expr.prim.lambda.closure]/7: the conversion function to pointer to
       function of the closure type `of`, of a non-generic lambda without a
       lambda-capture, declared where conversion functions are looked for */
    Checked declare_conversion(Class of);
    /* ... of a generic lambda, the specialization that converts to `to` */
    Analysed<Optional<Function>> conversion_candidate(Location at, Class of,
                                                      Type to);
    /* ... its definition, once a conversion chooses it */
    Checked define_conversion(Function made);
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
    Analysed<Captured> initialized(Location at, Type type, Expression value,
                                   bool directly);
    /* the type `entity` is declared of */
    static Type declared_type(Declaration entity);
    /* [temp.inst]: the lambda-expression of the closure type `from`, of a
       template, in the instantiation `substitution` (closure-type.cpp) */
    Analysed<Expression> instantiated(Location at, Closure from,
                                      Substitution &substitution);
    /* the uses in `lambda`'s body, its expressions from `body_start` on, of
       variables usable in constant expressions */
    Checked constant_names_captured(LambdaBody &lambda,
                                    ExpressionIndex body_start);
    /* the body of `call`, instantiated, when it is a closure type's
       operator() */
    static Optional<LambdaBody> instantiated_body(Function call,
                                                  Optional<LambdaBody &> outer);

  private:
    static Expression closure_object(Context &context, Location at,
                                     const LambdaBody &lambda);
    using Placeholders = ScratchFrame<PlaceholderParameter>;
    Analysed<DataMember> instantiated_capture(const Capture &capture,
                                              Expression value,
                                              const LambdaBody &lambda,
                                              Substitution &substitution);
    Analysed<Function> invoker(Closure closure, Function call);
    Function conversion(Class of, Function call);
    Checked declarator_specifiers(LambdaDeclarator declared, LambdaBody &lambda,
                                  syntax::LambdaSpecifiers &specifiers,
                                  AttributeEffects &effects);
    Checked object_parameter(LambdaExpression written, Closure closure,
                             const syntax::LambdaSpecifiers &specifiers,
                             FunctionParameters &list);
    void declare_operator(LambdaBody &lambda,
                          const ScratchFrame<TemplateParameter> &parameters,
                          Type returns, const FunctionParameters &list,
                          ConstexprKind constant,
                          const TemplateConstraints &constraints);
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
    Analysed<DataMember> add(Location at, Name name, Captured value,
                             CaptureKind kind, const LambdaBody &lambda);
    bool usable_in_constants(Variable variable, Location at);
    static Optional<LambdaBody &> capture_ready(Declaration entity,
                                                LambdaBody &lambda);
    void left_to_instantiation(Location at, Declaration entity,
                               LambdaBody &lambda);
    static bool can_capture(Declaration entity, LambdaBody &lambda);
    Checked instantiated_captures(Closure from, const LambdaBody &lambda,
                                  Function made, Substitution &substitution,
                                  bool dependent);
    Checked
    captures_not_shadowed(Closure closure, FunctionParameters list,
                          const ScratchFrame<TemplateParameter> &parameters);
    Checked operator_constraints(LambdaExpression written, LambdaBody &lambda,
                                 const Placeholders &auto_,
                                 ScratchFrame<TemplateParameter> &parameters,
                                 const FunctionParameters &declared_parameters,
                                 TemplateConstraints &constraints);
    Checked static_lambda(const syntax::LambdaSpecifiers &specifiers,
                          bool captures);
    void implicit_packs(Closure closure, Function call, uint32_t written);
    Checked body(syntax::CompoundStatement written, LambdaBody &lambda,
                 Type returns, FunctionParameters parameters);

    Context &context;
};

} // namespace cplusplus::sema2
