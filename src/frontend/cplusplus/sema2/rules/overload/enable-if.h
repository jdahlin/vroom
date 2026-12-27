/*
 * enable-if.h: [ext:gnu_attributes] clang's enable_if(condition, "message")
 * on a function: the function is viable for a call only when the condition,
 * evaluated with its parameters bound to the arguments, is a true constant
 * expression.  Functions that differ in their conditions are overloads.
 */
#pragma once

#include "../../context/context.h"
#include "../declaration/declarator-meaning.h"

namespace cplusplus::sema2
{

class EnableIfRules
{
  public:
    explicit EnableIfRules(Context &context) : context(context)
    {
    }
    /* the conditions `effects` gathered, given to the function `meaning`
       declares: the first `before` of them were written before its
       declarator, and see no parameters */
    Checked declared(const AttributeEffects &effects, uint32_t before,
                     DeclaratorMeaning &meaning);
    static bool has_conditions(Function f)
    {
        return static_cast<bool>(f.declared_parameters().conditions);
    }
    /* the first condition of `f` that a call with `arguments`, its
       parameters' in order, does not satisfy (none: it satisfies all) */
    Analysed<Optional<EnableIf>>
    unsatisfied(Location at, Function f,
                const ScratchFrame<Expression> &arguments);
    /* [ext:clang_diagnose_if]: the conditions `effects` gathered, of the
       function with the parameters `list`; in a class, analysed once it is
       complete, as [class.mem]/6 does the other parts of a declarator that
       name members */
    Checked diagnoses(const AttributeEffects &effects,
                      FunctionParameters &list);
    void
    deferred_diagnoses(const OwnedArray<Context::DeferredDiagnosis> &deferred);
    /* ... a call of `f` with `arguments`, converted to its parameters', on
       `object`, a glvalue */
    Checked diagnose(Location at, Function f,
                     const ScratchFrame<Expression> &arguments,
                     Optional<Expression> object = none_value);
    /* ... `f` named, not called: those conditions that say so of any call */
    Checked diagnose_named(Location at, Function f);
    /* the conditions hold whatever the arguments: its address may be
       taken */
    Analysed<bool> always_enabled(Function f);
    /* clang: "cannot take address of function 'f' because it has one or more
       non-tautological enable_if conditions" */
    Checked addressable(Location at, Function f);
    /* clang's order of two functions otherwise alike: more than 0, the
       conditions make `f` the better one; less: `g` */
    int order(Function f, Function g) const;

  private:
    Analysed<EnableIf> condition(SyntaxElement arguments, bool diagnosing);
    Analysed<EnableIf> parsed(SyntaxElement arguments, bool sees_parameters,
                              Optional<Scope> parameters, bool diagnosing,
                              Optional<Type> object = none_value);
    Checked judged(Location at, Function f,
                   CheckedSpan<const Optional<Expression>> arguments,
                   Optional<Expression> object, bool called);
    /* a specialization's, substituted when first needed */
    Checked instantiated(Function f);
    Analysed<Optional<EnableIf>>
    first_false(Function f, CheckedSpan<const Optional<Expression>> arguments);
    /* ... of `f` whose conditions are known */
    Analysed<Optional<EnableIf>>
    first_unmet(Function f, CheckedSpan<const Optional<Expression>> arguments);
    /* [expr.call]/7: the argument given to the parameter (none: it has no
       implicit conversion) */
    Analysed<Optional<Expression>> converted(Location at, Type parameter,
                                             Expression argument);

    Context &context;
};

/* [ext:gnu_attributes] unavailable: a use of `used`, a function, variable
   or data member, is ill-formed, but in another unavailable declaration */
Checked available(Context &context, Location at, Declaration used);

} // namespace cplusplus::sema2
