/* exception-specification.cpp: [except.spec] (exception-specification.h) */
#include "exception-specification.h"

namespace cplusplus::sema2
{

bool potentially_throwing(Expression e)
{
    return operand_effects(e).throwing;
}

/* [except.spec]/7: the implicit default constructor of `c` is
   potentially-throwing when a subobject's default construction or a
   default member initializer is */
static bool subobject_construction_throws(Class c)
{
    bool throws = false;
    for (BaseClass base : c.bases())
        throws = throws || default_construction_throws(base.base);
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (auto initializer = member->default_initializer()) {
            throws = throws || potentially_throwing(*initializer);
            continue;
        }
        if (auto inner = member->element_type().as_class())
            throws = throws || default_construction_throws(*inner);
    }
    return throws;
}

bool default_construction_throws(Class c)
{
    if (auto declared = c.default_constructor())
        return !non_throwing(*declared);
    return subobject_construction_throws(c);
}

/* [except.spec]/8: "The exception specification for an implicitly-declared
   destructor, or a destructor without a noexcept-specifier, is
   potentially-throwing if and only if any of the destructors for any of
   its potentially constructed subobjects is potentially-throwing or the
   destructor is virtual and the destructor of any virtual base class is
   potentially-throwing." */
static bool subobject_destruction_throws(Class c)
{
    bool throws = false;
    for (BaseClass base : c.bases())
        throws = throws || destruction_throws(base.base);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                throws = throws || destruction_throws(*inner);
    return throws;
}

bool destruction_throws(Class c)
{
    if (!c.has_nontrivial_destructor())
        return false;
    if (auto declared = c.destructor())
        return !non_throwing(*declared);
    return subobject_destruction_throws(c);
}

bool non_throwing(Function f)
{
    ParameterList parameters = f.parameters();
    if (parameters.non_throwing() || parameters.noexcept_written())
        return parameters.non_throwing();
    auto c = f.object_class();
    if (!c)
        return false;
    if (f.name().is_destructor())
        return !subobject_destruction_throws(*c);
    /* [except.spec]/7: defaulted, the implicit one's (of a copy, trivial
       today: a call of nothing) */
    if (f.is_defaulted())
        return !parameters.empty() || !subobject_construction_throws(*c);
    return false;
}

OperandEffects operand_effects(Expression e)
{
    OperandEffects found;
    switch (e.kind()) {
    /* (a noexcept-expression's own operand is unevaluated: a leaf) */
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    /* (a dependent operand is decided at instantiation: the
       noexcept-expression is value-dependent then) */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return found;
    /* (clang's: the probed operand's, though it is not run) */
    case ExpressionKind::ConstantProbe:
        return operand_effects(e.operand());
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
        found.throwing = !non_throwing(e.called());
        if (e.kind() == ExpressionKind::MemberCall)
            found.add(operand_effects(e.object_pointer()));
        for (Expression argument : e.arguments())
            found.add(operand_effects(argument));
        return found;
    /* [dcl.init]/8.2: the implicit default constructor's */
    case ExpressionKind::ValueInitialize:
        found.throwing = default_construction_throws(*e.type().as_class());
        return found;
    /* [dcl.init.aggr]: its elements' */
    case ExpressionKind::Aggregate:
        for (Expression element : e.arguments())
            found.add(operand_effects(element));
        return found;
    /* [except.spec]/13: a call through a pointer to a function whose type
       is not non-throwing is potentially-throwing */
    case ExpressionKind::IndirectCall:
        found = operand_effects(e.callee());
        found.throwing = !e.callee_type().is_noexcept();
        for (Expression argument : e.arguments())
            found.add(operand_effects(argument));
        return found;
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
    case ExpressionKind::Materialize:
        return operand_effects(e.operand());
    case ExpressionKind::Member:
        return operand_effects(e.object());
    case ExpressionKind::Binary:
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
        found = operand_effects(e.left());
        found.add(operand_effects(e.right()));
        return found;
    case ExpressionKind::Conditional:
        found = operand_effects(e.condition());
        found.add(operand_effects(e.if_true()));
        found.add(operand_effects(e.if_false()));
        return found;
    /* [expr.new]/23, /24: the allocation function's call, the object's
       initialization; [expr.new]/9: an array's length not known to be
       valid throws std::bad_array_new_length */
    case ExpressionKind::New: {
        NewForm form = e.new_form();
        if (form.dependent)
            return found;
        found.throwing =
            !form.reserved && !non_throwing(e.allocation_function());
        for (Expression operand : e.operands())
            found.add(operand_effects(operand));
        return found;
    }
    /* [expr.delete]/7, /9: the destructor's call; a deallocation function
       does not throw */
    case ExpressionKind::Delete: {
        found = operand_effects(e.operand());
        auto pointer = e.operand().type().as_pointer();
        if (e.delete_form().dependent || !pointer)
            return found;
        /* [expr.delete]/7: a destroying operator delete alone is called,
           unless the dynamic type's destructor decides */
        DeleteForm form = e.delete_form();
        if (!form.virtual_ && !non_throwing(e.deallocation_function()))
            found.throwing = true;
        if (form.destroying && !form.virtual_)
            return found;
        Type object = pointer->pointee();
        while (auto array = object.as_array())
            object = array->element();
        if (auto c = object.as_class(); c && object.is_complete())
            found.throwing = found.throwing || destruction_throws(*c);
        return found;
    }
    case ExpressionKind::Destroy:
        found = operand_effects(e.operand());
        if (auto c = e.destroyed_type().as_class())
            found.throwing = found.throwing || destruction_throws(*c);
        return found;
    /* [except.spec]/6.2 */
    case ExpressionKind::Throw:
        found.throwing = true;
        return found;
    /* [except.spec]/6.4: "a typeid expression applied to a (possibly
       parenthesized) built-in unary * operator applied to a pointer to a
       polymorphic class type" */
    case ExpressionKind::TypeId:
        if (auto object = e.identified_object();
            object && e.identifies_dynamic_type()) {
            found = operand_effects(*object);
            found.throwing =
                found.throwing || object->kind() == ExpressionKind::Indirection;
        }
        return found;
    /* [except.spec]/6.3: a dynamic_cast to a reference type */
    case ExpressionKind::DynamicCast:
        found = operand_effects(e.operand());
        found.throwing = found.throwing || !e.is_prvalue();
        return found;
    case ExpressionKind::Caught:
        return found;
    case ExpressionKind::PostIncrement:
        return operand_effects(e.operand());
    case ExpressionKind::Assignment:
        found.side_effects = true;
        found.add(operand_effects(e.assigned_object()));
        found.add(operand_effects(e.assigned_operand()));
        return found;
    }
    return found;
}

} // namespace cplusplus::sema2
