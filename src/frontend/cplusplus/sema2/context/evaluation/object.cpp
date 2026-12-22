/*
 * object.cpp: the objects of the active calls and their modification
 * (evaluator.h).
 */
#include "evaluator.h"
#include "../restore.h"

namespace cplusplus::sema2
{

static EvaluationResult unsupported_object(Location at, const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = at,
            .subclause = "expr.const",
            .what = what};
}

static EvaluationResult violation_of(Violation violation, Expression at)
{
    return {.status = EvaluationStatus::NotConstant,
            .violation = violation,
            .at = at};
}

void Evaluator::push_object(uint32_t count, DeclarationIndex variable,
                            bool constant)
{
    push({.variable = variable, .constant = constant});
    for (uint32_t i = 1; i < count; i++)
        push({.constant = constant});
}

/* [expr.mptr.oper]/2: the member the pointer designates, of the object */
Evaluator::Located Evaluator::locate_through_pointer(Expression glvalue)
{
    Located object = locate(glvalue.left());
    if (!object.slot)
        return object;
    EvaluationResult pointer = evaluate(glvalue.right());
    if (pointer.status != EvaluationStatus::Value)
        return {.failure = pointer};
    /* /6: "If the second operand is the null member pointer value, the
       behavior is undefined." */
    if (!pointer.value)
        return {.failure = violation_of(Violation::NullDereference, glvalue)};
    if (auto c = glvalue.left().type().as_class())
        if (auto offset =
                member_slot(*c, context.member_of_value(pointer.value)))
            return {.slot = *object.slot + *offset};
    /* (a member of a class derived from the object's type) */
    return {.failure =
                unsupported_object(glvalue.where(), "a member of this class")};
}

/* [expr.ref]: the member's slots within its object's */
Evaluator::Located Evaluator::locate_member(Expression glvalue)
{
    Located object = locate(glvalue.object());
    if (!object.slot)
        return object;
    if (auto c = glvalue.object().type().as_class())
        if (auto offset = member_slot(*c, glvalue.accessed_member()))
            return {.slot = *object.slot + *offset};
    return {.failure =
                unsupported_object(glvalue.where(), "a member of this class")};
}

void Evaluator::mark_mutable(uint32_t slot, Class c)
{
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto offset = member_slot(c, d);
        auto count = slot_count(member->type());
        if (!offset || !count)
            continue;
        if (member->is_mutable()) {
            for (uint32_t i = 0; i < *count; i++) {
                Binding binding = (*bindings)[slot + *offset + i];
                binding.unreadable = true;
                bindings->set(slot + *offset + i, binding);
            }
        } else if (auto inner = member->type().as_class()) {
            mark_mutable(slot + *offset, *inner);
        }
    }
}

Optional<Evaluator::Located> Evaluator::constant_object(Expression glvalue,
                                                        Variable variable)
{
    auto c = variable.type().as_class();
    if (!c)
        return none_value;
    auto count = class_slot_count(*c);
    auto initializer = variable.initializer();
    if (!count)
        return none_value;
    /* (its copy reads nothing, [class.copy.ctor]/14, so naming it may
       be constant) */
    if (!variable.is_constexpr() && c->is_empty())
        return Located{.failure = unsupported_object(
                           glvalue.where(), "a run-time object of an empty "
                                            "class")};
    if (!variable.is_constexpr() || !initializer)
        return Located{.failure = {.status = EvaluationStatus::NotConstant,
                                   .violation = Violation::NonConstantVariable,
                                   .at = glvalue,
                                   .variable = variable}};
    uint32_t slot = bindings->size();
    push_object(*count, variable.index(), false);
    EvaluationResult result = initialize(slot, variable.type(), *initializer);
    if (result.status != EvaluationStatus::Value)
        return Located{.failure = result};
    /* (made: from here on an object from outside the evaluation) */
    for (uint32_t i = 0; i < *count; i++) {
        Binding binding = (*bindings)[slot + i];
        binding.constant = true;
        bindings->set(slot + i, binding);
    }
    mark_mutable(slot, *c);
    return Located{.slot = slot};
}

/* [class.temporary]: an object for a prvalue, until its scope ends */
Evaluator::Located Evaluator::temporary(Expression materialize)
{
    Expression prvalue = materialize.operand();
    auto c = prvalue.type().as_class();
    auto count = slot_count(prvalue.type());
    if (!count || (c && c->has_nontrivial_destructor()))
        return {.failure = unsupported_object(materialize.where(),
                                              "a temporary of this type")};
    uint32_t slot = bindings->size();
    push_object(*count, {}, false);
    EvaluationResult result = initialize(slot, prvalue.type(), prvalue);
    if (result.status != EvaluationStatus::Value)
        return {.failure = result};
    return {.slot = slot};
}

uint32_t Evaluator::push(Binding binding)
{
    binding.serial = ++serials;
    uint32_t slot = bindings->size();
    bindings->append(binding);
    return slot;
}

uint64_t Evaluator::designator(uint32_t slot) const
{
    return (uint64_t{(*bindings)[slot].serial} << 32) | (slot + 1);
}

Evaluator::Located Evaluator::designated(uint64_t value, Expression at) const
{
    if (!value)
        return {.failure = violation_of(Violation::NullDereference, at)};
    uint32_t slot = static_cast<uint32_t>(value) - 1;
    if (!bindings || slot >= bindings->size() ||
        (*bindings)[slot].serial != value >> 32)
        return {.failure = violation_of(Violation::Expired, at)};
    return {.slot = slot};
}

Optional<Evaluator::Located> Evaluator::local(Expression glvalue,
                                              Variable variable) const
{
    if (!bindings)
        return none_value;
    for (uint32_t i = frame_base; i < bindings->size(); i++) {
        Binding binding = (*bindings)[i];
        if (binding.variable != variable.index())
            continue;
        if (binding.reference)
            return designated(binding.value, glvalue);
        return Located{.slot = i};
    }
    return none_value;
}

/* the value of the object in `slot`, read by `glvalue` */
EvaluationResult Evaluator::load(Expression glvalue, uint32_t slot)
{
    Binding binding = (*bindings)[slot];
    if (glvalue.type().is_volatile())
        return violation_of(Violation::None, glvalue);
    if (binding.unreadable)
        return violation_of(Violation::MutableRead, glvalue);
    if (!binding.initialized) {
        EvaluationResult result =
            violation_of(Violation::OutsideLifetime, glvalue);
        if (glvalue.kind() == ExpressionKind::Name)
            result.variable = glvalue.named().as_variable();
        return result;
    }
    return {.value = binding.value};
}

/* a read through a pointer, a reference-returning call or an operation
   that designates an object */
EvaluationResult Evaluator::read_designated(Expression glvalue)
{
    return with_objects([&] {
        Located object = locate(glvalue);
        if (!object.slot)
            return object.failure;
        return load(glvalue, *object.slot);
    });
}

EvaluationResult Evaluator::address(Expression glvalue)
{
    Located object = locate(glvalue);
    if (object.slot)
        return {.value = designator(*object.slot)};
    /* (an object outside the evaluation: its address is not modelled) */
    if (object.failure.violation == Violation::Modification)
        return unsupported_object(glvalue.where(), "an address constant");
    return object.failure;
}

/* the object a glvalue designates, within a call: [expr.const]/5.16 lets it
   be modified when its lifetime began within the evaluation */
Evaluator::Located Evaluator::locate(Expression glvalue)
{
    switch (glvalue.kind()) {
    case ExpressionKind::Name: {
        auto variable = glvalue.named().as_variable();
        if (!variable)
            break;
        if (auto object = local(glvalue, *variable))
            return *object;
        if (auto object = constant_object(glvalue, *variable))
            return *object;
        if (variable->type().as_reference() && variable->initializer())
            return {.failure = unsupported_object(
                        glvalue.where(), "a reference of an outer scope")};
        return {.failure = violation_of(Violation::Modification, glvalue)};
    }
    case ExpressionKind::Member:
        return locate_member(glvalue);
    case ExpressionKind::MemberPointerAccess:
        return locate_through_pointer(glvalue);
    case ExpressionKind::Indirection: {
        EvaluationResult pointer = evaluate(glvalue.operand());
        if (pointer.status != EvaluationStatus::Value)
            return {.failure = pointer};
        return designated(pointer.value, glvalue);
    }
    case ExpressionKind::Materialize:
        return temporary(glvalue);
    case ExpressionKind::Call: {
        EvaluationResult reference = evaluate(glvalue);
        if (reference.status != EvaluationStatus::Value)
            return {.failure = reference};
        return designated(reference.value, glvalue);
    }
    case ExpressionKind::Conversion:
        if (glvalue.conversion() == ConversionKind::Qualification ||
            glvalue.conversion() == ConversionKind::Identity)
            return locate(glvalue.operand());
        if (glvalue.conversion() == ConversionKind::DerivedToBase) {
            Located object = locate(glvalue.operand());
            if (!object.slot)
                return object;
            auto derived = glvalue.operand().type().as_class();
            auto base = glvalue.type().as_class();
            if (derived && base)
                if (auto offset = base_slot(*derived, *base))
                    return {.slot = *object.slot + *offset};
        }
        break;
    case ExpressionKind::Assignment:
        return assign(glvalue);
    case ExpressionKind::Comma: {
        EvaluationResult left = discard(glvalue.left());
        if (left.status != EvaluationStatus::Value)
            return {.failure = left};
        return locate(glvalue.right());
    }
    case ExpressionKind::Conditional: {
        EvaluationResult condition = evaluate(glvalue.condition());
        if (condition.status != EvaluationStatus::Value)
            return {.failure = condition};
        if (condition.value)
            return locate(glvalue.if_true());
        return locate(glvalue.if_false());
    }
    default:
        break;
    }
    return {.failure = unsupported_object(glvalue.where(),
                                          "an object of this kind in a "
                                          "constexpr function")};
}

/* [expr.ass]/1: "The right operand is sequenced before the left operand";
   /6: E1 of E1 op= E2 evaluated once */
Evaluator::Located Evaluator::assign(Expression assignment)
{
    Expression operand = assignment.assigned_operand();
    if (auto c = assignment.assigned_object().type().as_class())
        return assign_class(assignment, *c);
    EvaluationResult right = evaluate(operand);
    if (right.status != EvaluationStatus::Value)
        return {.failure = right};
    Located object = locate(assignment.assigned_object());
    if (!object.slot) {
        if (object.failure.violation == Violation::NonConstantVariable)
            object.failure.violation = Violation::Modification;
        return object;
    }
    Binding target = (*bindings)[*object.slot];
    if (target.constant || *object.slot < probe_floor)
        return {.failure = violation_of(Violation::Modification,
                                        assignment.assigned_object())};
    if (target.union_member && !target.initialized &&
        assignment.assigned_object().kind() != ExpressionKind::Member)
        return {.failure = violation_of(Violation::OutsideLifetime,
                                        assignment.assigned_object())};
    if (assignment.assigned_object().type().is_volatile())
        return {.failure = violation_of(Violation::None,
                                        assignment.assigned_object())};
    EvaluationResult value;
    {
        Binding old = (*bindings)[*object.slot];
        Restore<Optional<Assignment>> active(assigning);
        assigning = Assignment{.operand = operand,
                               .right = right.value,
                               .object = assignment.assigned_object(),
                               .slot = *object.slot};
        object.before = old.value;
        value = evaluate(assignment.assigned_value());
    }
    if (value.status != EvaluationStatus::Value)
        return {.failure = value};
    Binding binding = (*bindings)[*object.slot];
    binding.initialized = true;
    binding.value = value.value;
    bindings->set(*object.slot, binding);
    activate_assigned(assignment.assigned_object(), *object.slot);
    return object;
}

/* [class.union]/6: an assignment to a member makes it the active one */
void Evaluator::activate_assigned(Expression object, uint32_t slot)
{
    if (object.kind() != ExpressionKind::Member)
        return;
    auto c = object.object().type().as_class();
    if (!c || c->key() != ClassKey::Union)
        return;
    if (auto offset = member_slot(*c, object.accessed_member()))
        activate(slot - *offset, *c, object.accessed_member());
}

/* [class.copy.assign]/12: a trivial copy assignment */
Evaluator::Located Evaluator::assign_class(Expression assignment, Class c)
{
    Expression operand = assignment.assigned_operand();
    auto count = class_slot_count(c);
    if (!count)
        return {.failure = unsupported_object(assignment.where(),
                                              "an assignment of this class")};
    Located source;
    if (operand.is_prvalue()) {
        uint32_t slot = bindings->size();
        push_object(*count, {}, false);
        EvaluationResult result = initialize(slot, operand.type(), operand);
        if (result.status != EvaluationStatus::Value)
            return {.failure = result};
        source = {.slot = slot};
    } else {
        source = locate(operand);
    }
    if (!source.slot)
        return source;
    Located object = locate(assignment.assigned_object());
    if (!object.slot)
        return object;
    if ((*bindings)[*object.slot].constant || *object.slot < probe_floor)
        return {.failure = violation_of(Violation::Modification,
                                        assignment.assigned_object())};
    copy_slots(*object.slot, *source.slot, *count);
    return object;
}

/* [stmt.dcl]/2: an object of automatic storage duration, its lifetime
   beginning after its initialization ([basic.life]/1) */
Evaluator::Flow Evaluator::declare(Variable variable, Location at,
                                   bool initialize)
{
    Type type = variable.type();
    auto count = slot_count(type);
    if (variable.storage_duration() != StorageDuration::Automatic || !count)
        return {.jump = Jump::Done,
                .result = unsupported_object(at, "a variable of this kind in a "
                                                 "constexpr function")};
    bool reference = static_cast<bool>(type.as_reference());
    auto initializer = variable.initializer();
    if (auto c = type.as_class()) {
        uint32_t object = bindings->size();
        push_object(*count, variable.index(), false);
        if (!initialize)
            return {};
        EvaluationResult result;
        if (initializer)
            result = this->initialize(object, type, *initializer);
        else if (calling)
            result = default_initialize(object, *c, *calling);
        if (result.status != EvaluationStatus::Value)
            return {.jump = Jump::Done, .result = result};
        /* (destroyed once it is made) */
        if (c->has_nontrivial_destructor()) {
            Binding binding = (*bindings)[object];
            binding.destroyed_class = c;
            bindings->set(object, binding);
        }
        return {};
    }
    uint32_t slot =
        push({.variable = variable.index(), .reference = reference});
    if (!initializer || !initialize)
        return {};
    EvaluationResult value;
    if (reference)
        value = address(*initializer);
    else
        value = evaluate(*initializer);
    if (value.status != EvaluationStatus::Value)
        return {.jump = Jump::Done, .result = value};
    set_value(slot, value.value);
    return {};
}

/* [stmt.expr]/1: "The expression is a discarded-value expression" */
EvaluationResult Evaluator::discard(Expression e)
{
    if (e.kind() == ExpressionKind::Conversion &&
        e.conversion() == ConversionKind::ToVoid)
        e = e.operand();
    if (e.kind() == ExpressionKind::Conditional &&
        (e.type().is_void() || !e.is_prvalue())) {
        EvaluationResult condition = evaluate(e.condition());
        if (condition.status != EvaluationStatus::Value)
            return condition;
        if (condition.value)
            return discard(e.if_true());
        return discard(e.if_false());
    }
    /* [class.temporary]/4: destroyed at the end of the full-expression */
    if (auto c = e.type().as_class();
        c && e.is_prvalue() && c->has_nontrivial_destructor())
        return unsupported_object(e.where(), "a discarded temporary object");
    if (e.is_prvalue() || e.is_call())
        return evaluate(e);
    /* (a name's glvalue is not read: [expr.context]/2 aside, of a volatile
       one) */
    if (e.kind() == ExpressionKind::Name && !e.type().is_volatile())
        return {};
    if (e.kind() == ExpressionKind::Assignment && depth)
        return assign(e).failure;
    if (e.kind() == ExpressionKind::Comma) {
        EvaluationResult left = discard(e.left());
        if (left.status != EvaluationStatus::Value)
            return left;
        return discard(e.right());
    }
    if (e.kind() == ExpressionKind::Assignment)
        return evaluate(e);
    return unsupported_object(e.where(), "this discarded expression");
}

} // namespace cplusplus::sema2
