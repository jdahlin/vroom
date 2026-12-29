/*
 * dangling.cpp: [impl.clang] what a reference or a pointer is to, found
 * through the expression that makes it, and through the parameters of calls
 * declared [[clang::lifetimebound]] (dangling.h).
 */
module;

#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :rules_initialization;
import :rules_overload;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* a variable of automatic storage duration, or what a reference that is one
   was bound to */
void DanglingRules::name(Expression e, bool through_call)
{
    auto variable = e.named().as_variable();
    if (bound || !variable || variable->binding() ||
        variable->storage_duration() != StorageDuration::Automatic)
        return;
    if (!variable->type().as_reference()) {
        local(e.where(), *variable);
        return;
    }
    auto initializer = variable->initializer();
    if (initializer && !initializer->is_type_dependent() &&
        variable->scope().kind() != ScopeKind::FunctionParameters) {
        Restore<Optional<Location>> named(place, place.value_or(e.where()));
        refers(*initializer, through_call);
    }
}

/* a pointer, or an object that may hold one */
static bool may_point(Type type)
{
    return type.as_pointer() || type.as_class();
}

void DanglingRules::refers(Expression e, bool through_call)
{
    switch (e.kind()) {
    case ExpressionKind::Name: {
        name(e, through_call);
        return;
    }
    case ExpressionKind::Materialize:
        temporary(e.where(), through_call);
        /* (that temporary is kept, what it refers to is not) */
        if (bound && !through_call && may_point(e.operand().type()))
            points(e.operand(), false);
        return;
    case ExpressionKind::Member:
        if (!e.declaration()->as_data_member()->type().as_reference())
            refers(e.object(), through_call);
        return;
    case ExpressionKind::Conversion:
        /* (std::move and std::forward are conversions here) */
        {
            refers(e.operand(), through_call || e.is_moved());
            return;
        }
    case ExpressionKind::Indirection: {
        points(e.operand(), through_call);
        return;
    }
    case ExpressionKind::Comma: {
        refers(e.right(), through_call);
        return;
    }
    case ExpressionKind::Conditional:
        refers(e.operand(1), through_call);
        refers(e.operand(2), through_call);
        return;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall: {
        call(e);
        return;
    }
    default:
        return;
    }
}

void DanglingRules::points(Expression e, bool through_call)
{
    switch (e.kind()) {
    case ExpressionKind::AddressOf: {
        refers(e.operand(), through_call);
        return;
    }
    case ExpressionKind::Conversion:
        switch (e.conversion()) {
        case ConversionKind::ArrayToPointer: {
            refers(e.operand(), through_call);
            return;
        }
        case ConversionKind::Qualification:
        case ConversionKind::Identity:
        case ConversionKind::PointerToVoid:
        case ConversionKind::PointerFromVoid:
        case ConversionKind::DerivedToBase:
        case ConversionKind::DerivedToDirectBase:
        case ConversionKind::BaseToDerived: {
            points(e.operand(), through_call);
            return;
        }
        default:
            return;
        }
    case ExpressionKind::Binary:
        if (e.left().type().as_pointer()) {
            points(e.left(), through_call);
            return;
        }
        if (e.right().type().as_pointer())
            points(e.right(), through_call);
        return;
    case ExpressionKind::Comma: {
        points(e.right(), through_call);
        return;
    }
    case ExpressionKind::Conditional:
        points(e.operand(1), through_call);
        points(e.operand(2), through_call);
        return;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct: {
        call(e);
        return;
    }
    default:
        return;
    }
}

/* [impl.clang]: the object an assignment operator returns is its own */
static bool returns_its_object(Function f)
{
    if (!f.name().is_operator() || f.has_undeduced_return())
        return false;
    auto returned = f.return_type().as_reference();
    return returned && returned->is_lvalue() &&
           returned->referred().as_class() == f.object_class() &&
           is_assignment_operator(f.name().operator_token());
}

void DanglingRules::call(Expression e)
{
    Function f = e.called();
    uint32_t next = 0;
    if (e.kind() == ExpressionKind::MemberCall) {
        Expression object = e.operand(next++);
        if (f.declared_parameters().object_lifetimebound ||
            returns_its_object(f))
            points(object, true);
    }
    if (!f.declared_parameters().lifetimebound)
        return;
    for (Parameter parameter : f.parameters()) {
        if (next == e.operand_count())
            return;
        Expression argument = e.operand(next++);
        if (!parameter.lifetimebound)
            continue;
        if (parameter.type.as_reference())
            refers(argument, true);
        else
            points(argument, true);
    }
}

void DanglingRules::local(Location at, Variable variable)
{
    at = place.value_or(at);
    const char *what = "address of";
    if (reference)
        what = "reference to";
    const char *kind = "local variable";
    if (variable.scope().kind() == ScopeKind::FunctionParameters)
        kind = "parameter";
    context.warning(at, "return-stack-address",
                    "{} stack memory associated with {} '{}' returned", what,
                    kind, variable.name());
}

void DanglingRules::temporary(Location at, bool through_call)
{
    at = place.value_or(at);
    if (!bound) {
        const char *what = "address of";
        if (reference)
            what = "reference to";
        /* [stmt.return], P2748R5 */
        if (reference && !through_call &&
            context.has(LanguageFeature::ReturnedTemporaryIllFormed))
            result = context.ill_formed(
                at, "stmt.return", "returning {} local temporary object", what);
        else
            context.warning(at, "return-stack-address",
                            "returning {} local temporary object", what);
        return;
    }
    /* ([class.temporary]/6: its lifetime is the reference's) */
    if (!through_call)
        return;
    if (reference)
        context.warning(at, "dangling",
                        "temporary bound to local reference '{}' will be "
                        "destroyed at the end of the full-expression",
                        bound->name());
    else
        context.warning(at, "dangling",
                        "temporary whose address is used as value of local "
                        "variable '{}' will be destroyed at the end of the "
                        "full-expression",
                        bound->name());
}

void DanglingRules::initialized(Variable variable, Expression value)
{
    if (value.is_type_dependent())
        return;
    bound = variable;
    reference = variable.type().as_reference().has_value();
    if (reference)
        refers(value, false);
    else if (may_point(variable.type()))
        points(value, false);
}

Checked DanglingRules::returned(Type returns, Expression value)
{
    if (value.is_type_dependent())
        return done;
    reference = returns.as_reference().has_value();
    if (reference)
        refers(value, false);
    else if (may_point(returns))
        points(value, false);
    return result;
}

} // namespace cplusplus::sema2
} // extern "C++"
