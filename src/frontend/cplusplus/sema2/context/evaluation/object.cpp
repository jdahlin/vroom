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

/* the scalars of an object of `type`: one, or those of an aggregate class
   without bases, bit-fields or a destructor to run, in order; none of
   another */
static Optional<uint32_t> scalar_count(Type type)
{
    if (holds_value(type))
        return 1U;
    auto c = type.as_class();
    if (!c || !c->is_aggregate() || c->key() == ClassKey::Union ||
        c->bases().begin() != c->bases().end() || c->is_polymorphic() ||
        c->has_nontrivial_destructor())
        return none_value;
    uint32_t count = 0;
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        /* (a mutable member of an outer object is not read, /5.9: not
           told apart yet) */
        if (member->bit_width() || member->type().as_reference() ||
            member->is_mutable())
            return none_value;
        auto inner = scalar_count(member->type());
        if (!inner || *inner > 64 - count)
            return none_value;
        count += *inner;
    }
    return count;
}

void Evaluator::push_object(uint32_t count, DeclarationIndex variable,
                            bool constant)
{
    push({.variable = variable, .constant = constant});
    for (uint32_t i = 1; i < count; i++)
        push({.constant = constant});
}

EvaluationResult Evaluator::object(Type type, Expression init)
{
    auto count = scalar_count(type);
    if (!count || !*count)
        return unsupported_object(init.where(),
                                  "a constexpr object of this class");
    return with_objects([&] {
        uint32_t slot = bindings->size();
        push_object(*count, {}, false);
        EvaluationResult result = initialize(slot, type, init);
        bindings->truncate(slot);
        return result;
    });
}

/* [dcl.init.aggr]: each member of an aggregate from its element */
EvaluationResult Evaluator::initialize(uint32_t slot, Type type,
                                       Expression init)
{
    auto c = type.as_class();
    if (!c) {
        EvaluationResult value = evaluate(init);
        if (value.status != EvaluationStatus::Value)
            return value;
        Binding binding = (*bindings)[slot];
        binding.initialized = true;
        binding.value = value.value;
        bindings->set(slot, binding);
        return {};
    }
    if (init.kind() != ExpressionKind::Aggregate)
        return unsupported_object(init.where(),
                                  "this initialization of a class object");
    /* (a default member initializer's `this` is the aggregate's,
       [class.mem]/9) */
    uint64_t object = designator(slot);
    Expression::Arguments elements = init.arguments();
    auto element = elements.begin();
    uint32_t offset = 0;
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (element == elements.end())
            break;
        Restore<Optional<uint64_t>> outer(this_value);
        auto by_default = member->default_initializer();
        if (by_default && *by_default == *element)
            this_value = object;
        EvaluationResult result =
            initialize(slot + offset, member->type(), *element);
        if (result.status != EvaluationStatus::Value)
            return result;
        offset += *scalar_count(member->type());
        ++element;
    }
    return {};
}

/* [expr.ref]: the member's slots within its object's */
Evaluator::Located Evaluator::locate_member(Expression glvalue)
{
    Located object = locate(glvalue.object());
    if (!object.slot)
        return object;
    auto c = glvalue.object().type().as_class();
    if (c && scalar_count(glvalue.object().type())) {
        uint32_t offset = 0;
        for (Declaration d : c->members()) {
            auto member = d.as_data_member();
            if (!member)
                continue;
            if (Declaration(*member) == Declaration(glvalue.accessed_member()))
                return {.slot = *object.slot + offset};
            offset += *scalar_count(member->type());
        }
    }
    return {.failure =
                unsupported_object(glvalue.where(), "a member of this class")};
}

Optional<Evaluator::Located> Evaluator::constant_object(Expression glvalue,
                                                        Variable variable)
{
    auto count = scalar_count(variable.type());
    auto initializer = variable.initializer();
    if (!variable.type().as_class() || !count || !*count)
        return none_value;
    if (!variable.is_constexpr() || !initializer)
        return Located{.failure = {.status = EvaluationStatus::NotConstant,
                                   .violation = Violation::NonConstantVariable,
                                   .at = glvalue,
                                   .variable = variable}};
    uint32_t slot = bindings->size();
    push_object(*count, variable.index(), true);
    EvaluationResult result = initialize(slot, variable.type(), *initializer);
    if (result.status != EvaluationStatus::Value)
        return Located{.failure = result};
    return Located{.slot = slot};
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
        return {.failure = violation_of(Violation::Modification, glvalue)};
    }
    case ExpressionKind::Member:
        return locate_member(glvalue);
    case ExpressionKind::Indirection: {
        EvaluationResult pointer = evaluate(glvalue.operand());
        if (pointer.status != EvaluationStatus::Value)
            return {.failure = pointer};
        return designated(pointer.value, glvalue);
    }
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
    EvaluationResult right = evaluate(operand);
    if (right.status != EvaluationStatus::Value)
        return {.failure = right};
    Located object = locate(assignment.assigned_object());
    if (!object.slot) {
        if (object.failure.violation == Violation::NonConstantVariable)
            object.failure.violation = Violation::Modification;
        return object;
    }
    if ((*bindings)[*object.slot].constant)
        return {.failure = violation_of(Violation::Modification,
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
    return object;
}

/* [stmt.dcl]/2: an object of automatic storage duration, its lifetime
   beginning after its initialization ([basic.life]/1) */
Evaluator::Flow Evaluator::declare(Variable variable, Location at,
                                   bool initialize)
{
    Type type = variable.type();
    auto count = scalar_count(type);
    if (variable.storage_duration() != StorageDuration::Automatic || !count ||
        !*count)
        return {.jump = Jump::Done,
                .result = unsupported_object(at, "a variable of this kind in a "
                                                 "constexpr function")};
    bool reference = static_cast<bool>(type.as_reference());
    auto initializer = variable.initializer();
    if (type.as_class()) {
        uint32_t object = bindings->size();
        push_object(*count, variable.index(), false);
        if (!initializer || !initialize)
            return {};
        EvaluationResult result = this->initialize(object, type, *initializer);
        if (result.status != EvaluationStatus::Value)
            return {.jump = Jump::Done, .result = result};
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
    Binding binding = (*bindings)[slot];
    binding.initialized = true;
    binding.value = value.value;
    bindings->set(slot, binding);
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
