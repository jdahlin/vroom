/*
 * return-type-deduction.cpp: [dcl.spec.auto]/3, /10 a function's
 * placeholder return type, deduced from the operands of its return
 * statements as [dcl.type.auto.deduct] deduces a variable's from its
 * initializer.
 *
 * The first return statement decides the type for the rest of the function
 * ([dcl.spec.auto]/12), each later one must deduce the same.  In a template
 * the operands are kept as written, unconverted, and the type stays
 * undeduced: each specialization deduces its own ([dcl.spec.auto]/13: "the
 * instantiation occurs even if the function body contains a return
 * statement with a non-type-dependent operand").
 */
#include "statements.h"
#include "../../context/statement-nodes.h"
#include "../../context/expression-nodes.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [temp.deduct.call]/2: A of a P that is no reference */
static Type decayed(Context &context, Type argument)
{
    if (auto array = argument.as_array())
        return context.pointer_to(array->element());
    if (argument.as_function_type())
        return context.pointer_to(argument);
    return argument.unqualified();
}

/* [dcl.type.auto.deduct]/4: T' for the declared type `declared` and the
   operand `value`; none when the deduction fails */
static Optional<Type> deduced(Context &context, Type declared, Expression value)
{
    Type argument = value.type();
    if (declared.is_placeholder())
        return context.qualified(decayed(context, argument),
                                 declared.qualifiers());
    if (auto reference = declared.as_reference()) {
        Type referred = reference->referred();
        if (argument.is_void())
            return none_value;
        /* [temp.deduct.call]/3: auto&& of an lvalue */
        if (referred.is_placeholder()) {
            if (!reference->is_lvalue() && !referred.qualifiers().any() &&
                value.is_lvalue())
                return context.reference_to(argument, true);
            return context.reference_to(
                context.qualified(argument, referred.qualifiers()),
                reference->is_lvalue());
        }
        auto inner = deduced(context, referred, value);
        if (!inner)
            return none_value;
        return context.reference_to(*inner, reference->is_lvalue());
    }
    auto pointer = declared.as_pointer();
    auto from = decayed(context, argument).as_pointer();
    if (!pointer || !from || !pointer->pointee().is_placeholder())
        return none_value;
    Type pointee =
        context.qualified(from->pointee(), pointer->pointee().qualifiers());
    return context.qualified(context.pointer_to(pointee),
                             declared.qualifiers());
}

Checked StatementRules::deduce_return_type(Location at, Type type)
{
    Type now = *context.enclosing_return_type();
    if (now.contains_placeholder()) {
        context.return_type_deduced(type);
        return done;
    }
    /* [dcl.spec.auto]/10: "If the type that replaces the placeholder type
       is not the same in each deduction, the program is ill-formed" */
    if (now == type)
        return done;
    return context.ill_formed(at, "dcl.spec.auto",
                              "'auto' in return type deduced as '{}' here but "
                              "deduced as '{}' in earlier return statement",
                              type, now);
}

/* [dcl.spec.auto]/3: "If the function has no return statements ... or
   its return statements have no operand": deduced as from void() */
Checked StatementRules::deduce_void_return(Location at)
{
    Optional<Type> declared = context.placeholder_return_type();
    if (!declared || context.in_template() || context.nesting.discarded)
        return done;
    Type void_ = Type::fundamental(FundamentalType::Void);
    if (!declared->is_placeholder())
        return context.ill_formed(at, "dcl.spec.auto",
                                  "cannot deduce return type '{}' from "
                                  "omitted return expression",
                                  *declared);
    return deduce_return_type(at,
                              context.qualified(void_, declared->qualifiers()));
}

Analysed<Statement> StatementRules::return_value(Location at, Expression value)
{
    if (auto declared = context.placeholder_return_type()) {
        if (value.is_type_dependent() || context.in_template() ||
            context.nesting.discarded)
            return new (context) ReturnNode(at, value);
        auto type = deduced(context, *declared, value);
        if (!type)
            return context.ill_formed(
                value.where(), "dcl.spec.auto",
                "cannot deduce return type '{}' from returned value of type "
                "'{}'",
                *declared, value.type());
        if (Checked checked = deduce_return_type(value.where(), *type);
            !checked)
            return checked.failure();
    }
    Type returns = *context.enclosing_return_type();
    /* [stmt.return]/2: "A return statement with an operand of type void
       shall be used only in a function whose return type is cv void." */
    if (value.type().is_void()) {
        if (returns.is_void())
            return new (context) ReturnNode(at, value);
        return context.ill_formed(value.where(), "stmt.return",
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
    auto result = initialization.copy_initialize(returns, value);
    if (!result)
        return result.failure();
    return new (context) ReturnNode(at, *result);
}

} // namespace cplusplus::sema2
