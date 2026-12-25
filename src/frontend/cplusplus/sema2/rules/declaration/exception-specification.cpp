/*
 * exception-specification.cpp: [except.spec] a function declarator's
 * noexcept-specifier, the exception specification of its function type
 * ([dcl.fct]/8).
 *
 *     noexcept-specifier:
 *         noexcept ( constant-expression )
 *         noexcept
 *
 * (C++20 has no dynamic-exception-specification; [diff.cpp17.except]/1
 * removed throw ( ), which clang still takes as noexcept(true) [impl.clang])
 */
#include "../template/unexpanded-packs.h"
#include "declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../template/implied-checks.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* [diff.cpp14.except]/1: a dynamic-exception-specification, which C++17
   removed; its types are analysed all the same, the dependent ones again
   where the exception specification is instantiated ([impl.clang]) */
void DeclarationRules::dynamic_exceptions(SyntaxElement written,
                                          FunctionParameters &list)
{
    Type truth = Type::fundamental(FundamentalType::Bool);
    Optional<Expression> thrown;
    ScratchFrame<syntax::ExceptionType> types(context.scratch);
    syntax::exception_types(written, &types);
    for (syntax::ExceptionType one : types) {
        auto type = type_id(one.type);
        if (!type || one.pack)
            continue;
        if (!expanded(context, *type, context.location(one.type),
                      "exception type") ||
            !type->is_dependent())
            continue;
        /* (what is false once its type is instantiated) */
        std::array both{*type, *type};
        Expression same = new (context)
            TypeTraitExpression(one.type, truth, 0, TypeTraitKind::IsSame,
                                {both.data(), both.size()});
        Expression potentially = new (context)
            UnaryExpression(one.type, UnaryOperator::Not, same, truth);
        if (thrown)
            potentially = new (context)
                LogicalExpression(one.type, true, *thrown, potentially);
        thrown = potentially;
    }
    /* (a potentially throwing function: its definition, which calls
       std::unexpected, is refused by unexpected_exceptions) */
    if (context.has(LanguageFeature::DynamicExceptionSpecifications)) {
        list.noexcept_written = true;
        list.dynamic_exceptions = true;
        return;
    }
    if (thrown)
        list.exception =
            context.exception_specification({.state = ExceptionState::Dependent,
                                             .expression = thrown->index()});
    context.ill_formed(written, "diff.cpp14.except",
                       "ISO C++17 does not allow dynamic exception "
                       "specifications");
}

/* [diff.cpp14.except]/1: before C++17 a function calls std::unexpected for
   an exception its dynamic-exception-specification does not allow */
Checked DeclarationRules::unexpected_exceptions(Location at,
                                                const FunctionParameters &list)
{
    if (!list.dynamic_exceptions)
        return done;
    return context.not_yet(at, "except.spec",
                           "a definition with a dynamic exception "
                           "specification that names types");
}

/* [except.spec]/2: "The noexcept-specifier noexcept without a
   constant-expression is equivalent to the noexcept-specifier
   noexcept(true)."  [class.mem]/6: of a member function, a complete-class
   context */
Checked DeclarationRules::noexcept_specifier(SyntaxElement written,
                                             FunctionParameters &list,
                                             bool declares)
{
    list.noexcept_written = true;
    /* (noexcept alone; [diff.cpp17.except]/1: throw ( ), which clang still
       takes as noexcept(true) [impl.clang]) */
    SyntaxElement argument = syntax::noexcept_argument(written);
    if (!argument) {
        list.non_throwing = true;
        return done;
    }
    Scope region = *context.parameter_list(list).declarator_scope();
    Optional<Type> object;
    if (declares)
        object = declarator_object(list);
    if (declares && declarator_of != DeclaratorOf::Other &&
        declarator_of != DeclaratorOf::Typedef && pending_exceptions) {
        list.exception = context.exception_specification({});
        pending_exceptions->append({.specification = *list.exception,
                                    .argument = argument,
                                    .parameters = region,
                                    .object = object,
                                    .id = {},
                                    .earlier = none_value,
                                    .later = {}});
        return done;
    }
    DeclaratorScope in(context, region, object);
    Restore<DeclaratorOf> of(declarator_of, DeclaratorOf::Other);
    /* [temp.deduct]/8: no part of the template's immediate context */
    Restore<bool> signature(context.collecting_obligations, false);
    /* (instantiated when needed, [temp.inst]/15: no check is kept) */
    Restore<bool> lazy(context.saves_checks, false);
    auto found = exception_specification(argument);
    if (!found)
        return found.failure();
    list.non_throwing = found->non_throwing;
    if (found->state != ExceptionState::Known)
        list.exception = context.exception_specification(*found);
    return done;
}

Analysed<ExceptionSpecification>
DeclarationRules::exception_specification(SyntaxElement argument)
{
    InitializerChecks checks(context);
    auto analysed = ExpressionRules(context).expression(argument);
    if (!analysed)
        return analysed.failure();
    if (Checked checked =
            expanded(context, *analysed, analysed->where(), "expression");
        !checked)
        return checked.failure();
    auto found = ExpressionRules(context).exception_specification(
        context.location(argument), *analysed);
    if (!found || checks.empty())
        return found;
    /* (one whose value is known is never instantiated) */
    if (found->state != ExceptionState::Dependent)
        return context.not_yet(argument, "temp.names",
                               "a constrained alias template with dependent "
                               "arguments in a noexcept-specifier whose value "
                               "does not depend on them");
    checks.keep(context.expression(*found->expression));
    return found;
}

/* [dcl.fct.spec]/4: "In an explicit-specifier, the constant-expression, if
   supplied, shall be a contextually converted constant expression of type
   bool ([expr.const]).  The explicit-specifier explicit without a
   constant-expression is equivalent to the explicit-specifier
   explicit(true).  If the constant expression evaluates to true, the
   function is explicit.  Otherwise, the function is not explicit." */
Checked DeclarationRules::explicit_specifier(ExplicitSpecifier written,
                                             DeclSpecifiers &specifiers)
{
    if (Checked once = one_explicit(specifiers, written, true); !once)
        return once;
    SyntaxElement condition = syntax::explicit_condition(written);
    auto analysed = ExpressionRules(context).expression(condition);
    if (!analysed)
        return analysed.failure();
    if (Checked checked =
            expanded(context, *analysed, analysed->where(), "expression");
        !checked)
        return checked.failure();
    auto known = ExpressionRules(context).exception_specification(
        context.location(condition), *analysed, "explicit specifier argument");
    if (!known)
        return known.failure();
    if (known->state == ExceptionState::Dependent)
        specifiers.explicit_condition = *analysed;
    else
        specifiers.explicit_false = !known->non_throwing;
    return done;
}

/* [impl.clang]: a repeated explicit is a warning, one with a condition an
   error */
Checked DeclarationRules::one_explicit(DeclSpecifiers &specifiers,
                                       SyntaxElement specifier, bool condition)
{
    SyntaxElement earlier = specifiers.explicit_;
    specifiers.explicit_ = specifier;
    if (!earlier)
        return done;
    if (condition || !earlier.is_token())
        return context.ill_formed(specifier, "dcl.fct.spec",
                                  "duplicate '{}' declaration specifier",
                                  "explicit");
    context.extension_warning(
        context.location(specifier), "duplicate-decl-specifier",
        "duplicate '{}' declaration specifier", "explicit");
    return done;
}

void DeclarationRules::declared_explicit(Function declared,
                                         const DeclSpecifiers &specifiers)
{
    if (specifiers.explicit_condition)
        declared.explicit_if(context, *specifiers.explicit_condition);
    else if (specifiers.explicit_ && !specifiers.explicit_false)
        declared.mark_explicit(context);
}

/* [class.mem]/6: each a recovery point, as the members' bodies */
void DeclarationRules::deferred_exceptions(
    const OwnedArray<DeferredException> &deferred)
{
    for (const DeferredException &pending : deferred) {
        DeclaratorScope in(context, pending.parameters, pending.object);
        ExceptionSpecification known;
        if (auto found = exception_specification(pending.argument))
            known = *found;
        else
            known.state = failed_exception(found.failure());
        context.set_exception_specification(pending.specification, known);
        if (pending.earlier)
            (void)same_exception_specification(
                pending.id, *pending.earlier,
                context.parameter_list(pending.later));
    }
}

ExceptionState failed_exception(Failed failed)
{
    if (failed.why == Failure::Unsupported)
        return ExceptionState::Unsupported;
    return ExceptionState::Diagnosed;
}

/* [except.spec]/2: "In a noexcept-specifier, the constant-expression, if
   supplied, shall be a contextually converted constant expression of type
   bool ([expr.const]); that constant expression is the exception
   specification of the function type in which the noexcept-specifier
   appears." */
Analysed<ExceptionSpecification>
ExpressionRules::exception_specification(Location at, Expression argument,
                                         const char *what)
{
    if (argument.is_type_dependent() || argument.is_value_dependent())
        return ExceptionSpecification{.state = ExceptionState::Dependent,
                                      .expression = argument.index()};
    InitializationRules initialization(context);
    auto prvalue = initialization.pointer_value(argument);
    /* [expr.const]/10: no boolean conversion from std::nullptr_t */
    if (prvalue &&
        prvalue->type().fundamental_type() == FundamentalType::StdNullptrT)
        return context.ill_formed(at, "expr.const",
                                  "conversion from '{}' to 'bool' is not "
                                  "allowed in a converted constant expression",
                                  prvalue->type());
    if (prvalue && !prvalue->type().is_integral()) {
        auto converted = contextually_converted(at, argument);
        if (!converted)
            return converted.failure();
        if (!*converted)
            return not_contextually_bool(at, argument);
        prvalue = **converted;
    }
    if (!prvalue)
        return prvalue.failure();
    Type type = prvalue->type();
    ConstantExpressionRules(context).constant_evaluated(*prvalue);
    auto value = initialization.constant_value(*prvalue);
    if (!value)
        return value.failure();
    if (!*value) {
        Failed failed = context.ill_formed(
            at, "except.spec", "{} is not a constant expression", what);
        initialization.explain_not_constant(*prvalue, type);
        return failed;
    }
    /* [expr.const]/10: a converted constant expression allows no
       narrowing conversion ([dcl.init.list]/7.4: an integer to bool is
       one, unless its value fits) */
    ConstantValue v = **value;
    if (type.representation() != FundamentalType::Bool && v.bits() > 1) {
        WideInteger shown = context.shown_integer(v, type.representation());
        return context.ill_formed(at, "except.spec",
                                  "{} evaluates to {}, which cannot be "
                                  "narrowed to type '{}'",
                                  what, shown,
                                  Type::fundamental(FundamentalType::Bool));
    }
    return ExceptionSpecification{.state = ExceptionState::Known,
                                  .non_throwing = !(v == ConstantValue{})};
}

} // namespace cplusplus::sema2
