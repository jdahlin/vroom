/*
 * throw-expression.cpp: [expr.throw] Throwing an exception.
 *
 *     throw-expression:
 *         throw assignment-expression_opt
 */
module;

#include <array>

module cplusplus;

import :internal;
import :context;
import :rules_class;
import :rules_initialization;
import :rules_template;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

Analysed<Expression> ExpressionRules::throw_expression(ThrowExpression written)
{
    Location at = context.location(SyntaxElement(written));
    if (Checked allowed = exceptions_available(context, at, "throw"); !allowed)
        return allowed.failure();
    SyntaxElement operand = syntax::thrown_operand(written);
    if (!operand)
        return new (context) ThrowNode(at, none_value);
    auto value = expression(operand);
    if (!value)
        return value.failure();
    return throw_value(at, *value);
}

/* [class.copy.elision]/3.2: moved from is "an implicitly movable entity whose
   scope does not extend beyond the compound-statement of the innermost
   try-block or function-try-block (if any)" */
static bool moved_when_thrown(const Context &context, Expression operand)
{
    if (!InitializationRules::is_implicitly_movable(operand))
        return false;
    Scope declared = operand.named().scope();
    for (Optional<Scope> s = context.scope(); s && !(*s == declared);
         s = s->enclosing())
        if (s->entry() == ScopeEntry::Try)
            return false;
    return true;
}

/* [expr.throw]/2: "the type of the exception object is determined by
   removing any top-level cv-qualifiers from the static type of the operand
   and adjusting the type from “array of T” or function type T to “pointer
   to T”"; [except.throw]/3: the exception object is copy-initialized from
   it */
Analysed<Expression> ExpressionRules::throw_value(Location at,
                                                  Expression operand)
{
    if (operand.is_type_dependent())
        return new (context) ThrowNode(at, operand);
    Type type = operand.type();
    if (type.is_void())
        return context.ill_formed(at, "except.throw",
                                  "cannot throw object of incomplete type "
                                  "'{}'",
                                  type);
    if (type.is_externref())
        return context.ill_formed(at, "except.throw",
                                  "cannot throw a WebAssembly reference type");
    if (type.is_scalable())
        return context.ill_formed(at, "impl.clang",
                                  "cannot throw object of sizeless type '{}'",
                                  type);
    Type object = context.adjusted_parameter(type).unqualified();
    auto pointer = object.as_pointer();
    Type complete = object;
    if (pointer)
        complete = pointer->pointee();
    if (Checked made = TemplateRules(context).complete(complete); !made)
        return made.failure();
    /* [except.throw]/3: "If the type of the exception object would be an
       incomplete type, an abstract class type ([class.abstract]), or a
       pointer to an incomplete type other than cv void the program is
       ill-formed." */
    if (!complete.is_complete() && !complete.as_function_type() &&
        !(pointer && complete.is_void())) {
        if (pointer)
            return context.ill_formed(at, "except.throw",
                                      "cannot throw pointer to object of "
                                      "incomplete type '{}'",
                                      complete);
        return context.ill_formed(at, "except.throw",
                                  "cannot throw object of incomplete type "
                                  "'{}'",
                                  complete);
    }
    if (auto c = object.as_class()) {
        const std::array asked = {object};
        auto abstract =
            trait_value(at, TypeTraitKind::IsAbstract, {asked.data(), 1});
        if (!abstract)
            return abstract.failure();
        if (abstract->value() != ConstantValue{})
            return context.ill_formed(at, "class.abstract",
                                      "cannot throw an object of abstract "
                                      "type '{}'",
                                      object);
        /* [except.throw]/5: "The destructor is potentially invoked" */
        if (Checked checked = AccessRules(context).destructor_accessible(
                at, *c, AccessRules::Destroyed::Variable);
            !checked)
            return checked.failure();
    }
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary,
                  .written = {},
                  .place = at});
    auto made = Analysed<Expression>(operand);
    if (moved_when_thrown(context, operand))
        made = initialization.returned_value(object, operand);
    else
        made = initialization.copy_initialize(object, operand);
    if (!made)
        return made.failure();
    if (auto c = object.as_class())
        copied_by_library(*c, at);
    return new (context) ThrowNode(at, *made);
}

/* [impl.clang], Microsoft's ABI: its run-time library copies the exception
   object, or the part that is a base class `c`, for a handler and for
   std::exception_ptr.  A class it cannot copy may be thrown all the same */
void ExpressionRules::copied_by_library(Class c, Location at)
{
    HackShare hack_share(33);
    if (!context.microsoft_layout() || context.in_template() ||
        context.exception_copy(c))
        return;
    for (BaseClass base : c.bases())
        if (base.access == MemberAccess::Public)
            copied_by_library(base.base, at);
    Type type = Type::of_class(c);
    Diagnostics::Trap trap(context);
    auto made =
        InitializationRules(context,
                            {.kind = InitializedEntity::Kind::Temporary,
                             .written = {},
                             .place = at})
            .copy_initialize(type, new (context) CaughtObject(at, type));
    trap.answered();
    if (made)
        context.set_exception_copy(c, *made);
}

} // namespace cplusplus::sema

} // extern "C++"
