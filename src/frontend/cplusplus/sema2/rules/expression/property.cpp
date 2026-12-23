/*
 * property.cpp: [ext:microsoft_declspec] a __declspec(property) member
 * named by a class member access: a use reads it through its get= function,
 * an assignment or increment writes it through its put= function, with the
 * subscripts of `x.p[i][j]` as the leading arguments of both ([impl.clang]
 * clang's pseudo-object: of `x.p += e`, the object, then e, then get, then
 * put; the value of an assignment is what put= returns).
 *
 * The property stays a Property expression until it is used.  In a
 * template it stays one inside a Dependent operation, and its calls are made
 * when that operation is substituted.
 */
#include "../../context/context.h"
#include "../../context/expression-nodes.h"
#include "../initialization/initialization.h"
#include "../class/access.h"
#include "../class/member-lookup.h"
#include "expressions.h"

namespace cplusplus::sema2
{

/* what evaluating `e` again neither changes nor depends on: a name, this, a
   member or base of such, a literal */
static bool repeatable(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::Literal:
    case ExpressionKind::Enumerator:
    case ExpressionKind::Constant:
        return true;
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Indirection:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Conversion:
    case ExpressionKind::Member:
        return repeatable(e.operand(0));
    default:
        return false;
    }
}

static bool is_literal(Expression e)
{
    return e.kind() == ExpressionKind::Literal ||
           e.kind() == ExpressionKind::Constant ||
           e.kind() == ExpressionKind::Enumerator;
}

/* `body`, after `shared`, which its operands that are `shared` read once */
static Expression evaluated_once(Context &context, Location at,
                                 Expression shared, Expression body)
{
    Expression always = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Bool), 1,
                          LiteralCategory::Boolean);
    return new (context) ConditionalChoice(at, always, body, body, body.type(),
                                           body.category(), shared);
}

Expression ExpressionRules::property_node(Location at, Property property,
                                          Expression object)
{
    ScratchFrame<Expression> none(context.scratch);
    if (object.is_prvalue())
        object = new (context) Materialize(object);
    return new (context) PropertyNode(at, property, object, none);
}

Expression ExpressionRules::property_subscripted(Expression property,
                                                 Expression index)
{
    ScratchFrame<Expression> indices(context.scratch);
    for (uint32_t i = 1; i < property.operand_count(); i++)
        indices.append(property.operand(i));
    indices.append(index);
    return new (context)
        PropertyNode(property.where(), *property.declaration()->as_property(),
                     property.operand(0), indices);
}

/* the call of the property's get= function, or (`value`) of its put= */
Analysed<Expression> ExpressionRules::property_call(Expression property,
                                                    Optional<Expression> value)
{
    Location at = property.where();
    Property declared = *property.declaration()->as_property();
    Optional<Name> accessor = declared.getter();
    if (value)
        accessor = declared.setter();
    if (!accessor) {
        const char *which = "getter";
        if (value)
            which = "setter";
        return context.ill_formed(at, "ext:microsoft_declspec",
                                  "no {} defined for property '{}'", which,
                                  declared.name());
    }
    Expression object = property.operand(0);
    Class of = *object.type().as_class();
    auto found = MemberLookupRules(context).lookup(of, *accessor, at);
    if (!found)
        return found.failure();
    if (found->found.empty())
        return context.ill_formed(at, "ext:microsoft_declspec",
                                  "cannot find suitable {} for property '{}'",
                                  *accessor, declared.name());
    ScratchFrame<Expression> arguments(context.scratch);
    for (uint32_t i = 1; i < property.operand_count(); i++)
        arguments.append(property.operand(i));
    if (value)
        arguments.append(*value);
    ScratchFrame<SyntaxElement> written(context.scratch);
    bool functions = true;
    for (Declaration d : found->found)
        functions = functions && (d.as_function() || d.as_template());
    if (!functions)
        return context.not_yet(at, "ext:microsoft_declspec",
                               "a property accessor that is no function");
    if (waits_for_instantiation(found->found, arguments)) {
        Expression callee = new (context) DependentMemberNode(
            at, object,
            context.dependent_name_type(Type::placeholder(), *accessor), false,
            WrittenQualifier());
        return dependent_call(at, callee, arguments);
    }
    return member_function_call(SyntaxElement(), at, *accessor, object,
                                found->found, arguments, written, at);
}

Analysed<Expression> ExpressionRules::property_read(Expression property)
{
    return property_call(property, none_value);
}

/* the property with the object (and the subscripts) that must be evaluated
   once: `shared` the one to share (none: all are repeatable) */
Checked ExpressionRules::property_reused(Expression property,
                                         Optional<Expression> &shared)
{
    for (uint32_t i = 1; i < property.operand_count(); i++)
        if (!repeatable(property.operand(i)))
            return context.not_yet(property.where(), "ext:microsoft_declspec",
                                   "an update of a property with this "
                                   "subscript");
    if (!repeatable(property.operand(0)))
        shared = property.operand(0);
    return done;
}

Analysed<Expression>
ExpressionRules::property_assignment(Location at,
                                     Optional<BinaryOperator> compound,
                                     Expression property, Expression right)
{
    if (!compound)
        return property_call(property, right);
    Optional<Expression> shared;
    if (Checked checked = property_reused(property, shared); !checked)
        return checked.failure();
    /* (the right operand is evaluated before the property is read) */
    if (!is_literal(right)) {
        auto value = InitializationRules(context).pointer_value(right);
        if (!value)
            return value.failure();
        if (shared || value->type().as_class())
            return context.not_yet(at, "ext:microsoft_declspec",
                                   "a compound assignment to a property of "
                                   "these operands");
        right = *value;
        shared = right;
    }
    auto old = property_read(property);
    if (!old)
        return old.failure();
    auto computed = binary_values(at, *compound, *old, right);
    if (!computed)
        return computed.failure();
    auto stored = property_call(property, *computed);
    if (!stored || !shared)
        return stored;
    return evaluated_once(context, at, *shared, *stored);
}

Analysed<Expression> ExpressionRules::property_increment(Location at,
                                                         uint8_t how,
                                                         Expression property)
{
    BinaryOperator op = BinaryOperator::Add;
    if (how & 1)
        op = BinaryOperator::Subtract;
    bool postfix = (how & 2) != 0;
    Expression one = new (context)
        LiteralExpression(at, Type::fundamental(FundamentalType::Int), 1,
                          LiteralCategory::Integer);
    if (!postfix)
        return property_assignment(at, op, property, one);
    /* the value is what get= returned before the put */
    Optional<Expression> shared;
    if (Checked checked = property_reused(property, shared); !checked)
        return checked.failure();
    if (shared)
        return context.not_yet(at, "ext:microsoft_declspec",
                               "a postfix increment of a property of this "
                               "object");
    auto read = property_read(property);
    if (!read)
        return read.failure();
    Expression old = *read;
    if (old.type().as_class() && old.is_prvalue())
        old = new (context) Materialize(old);
    auto computed = binary_values(at, op, old, one);
    if (!computed)
        return computed.failure();
    auto stored = property_call(property, *computed);
    if (!stored)
        return stored;
    return evaluated_once(context, at, old,
                          new (context) CommaResult(at, *stored, old));
}

} // namespace cplusplus::sema2
