/*
 * model.cpp: the model's handles, read from storage.
 */
module;

#include <atomic>
#include <algorithm>
#include <ranges>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :model;

extern "C++" {

namespace cplusplus::sema
{

bool Expression::right_first() const
{
    return home->expressions[slot].right_first;
}

bool Expression::lowering_nonconstant() const
{
    return home->expressions[slot].lowering_nonconstant;
}

Declaration Expression::named() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if (record.kind == ExpressionKind::Enumerator)
        return {*home, record.payload.name.declaration};
    return {*home, record.of(ExpressionKind::Name).name.declaration};
}

Expression Expression::without_conversions() const
{
    Expression e = *this;
    while (e.kind() == ExpressionKind::Conversion)
        e = e.operand();
    return e;
}

Expression Expression::returned_call() const
{
    Expression e = *this;
    while (e.kind() == ExpressionKind::Conversion ||
           e.kind() == ExpressionKind::LvalueToRvalue ||
           e.kind() == ExpressionKind::Materialize)
        e = e.operand();
    return e;
}

Expression Expression::operand() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if (record.kind == ExpressionKind::Conversion)
        return {*home, record.payload.conversion.prvalue};
    if (record.kind == ExpressionKind::ArrayElement)
        return {*home, record.payload.element.array};
    if (record.kind == ExpressionKind::Forwarded)
        return {*home, record.payload.unary.glvalue};
    if (record.kind == ExpressionKind::AddressOf ||
        record.kind == ExpressionKind::Materialize ||
        record.kind == ExpressionKind::BitCast ||
        record.kind == ExpressionKind::PostIncrement ||
        record.kind == ExpressionKind::DynamicCast ||
        record.kind == ExpressionKind::Indirection ||
        record.kind == ExpressionKind::VariableBound ||
        record.kind == ExpressionKind::BlockLiteral)
        return {*home, record.payload.unary.glvalue};
    if (record.kind == ExpressionKind::Unary)
        return {*home, record.payload.unary_operation.operand};
    if (record.kind == ExpressionKind::Delete)
        return {*home, record.payload.deallocating.operand};
    if (record.kind == ExpressionKind::Destroy)
        return {*home, record.payload.destroying.object};
    if (record.kind == ExpressionKind::Noexcept ||
        record.kind == ExpressionKind::ConstantProbe)
        return {*home, record.payload.noexcept_.operand};
    if (record.kind == ExpressionKind::Designated)
        return {*home, record.payload.designated.clause};
    if (record.kind == ExpressionKind::Constant ||
        record.kind == ExpressionKind::OffsetOf)
        return {*home, record.payload.evaluated.invocation};
    return {*home,
            record.of(ExpressionKind::LvalueToRvalue).lvalue_to_rvalue.glvalue};
}

UnaryOperator Expression::unary_operator() const
{
    return home->expressions[slot].of(ExpressionKind::Unary).unary_operation.op;
}

BinaryOperator Expression::binary_operator() const
{
    return home->expressions[slot].of(ExpressionKind::Binary).binary.op;
}

uint32_t Expression::element_loop() const
{
    return home->expressions[slot].of(ExpressionKind::ArrayElement).element.up;
}

Expression Expression::left() const
{
    const Storage::ExpressionRecord &e = home->expressions[slot];
    if (e.kind == ExpressionKind::Logical || e.kind == ExpressionKind::Comma ||
        e.kind == ExpressionKind::MemberPointerAccess ||
        e.kind == ExpressionKind::VectorElement ||
        e.kind == ExpressionKind::Elementwise)
        return {*home, e.payload.sequenced.left};
    return {*home, e.of(ExpressionKind::Binary).binary.left};
}

Expression Expression::right() const
{
    const Storage::ExpressionRecord &e = home->expressions[slot];
    if (e.kind == ExpressionKind::Logical || e.kind == ExpressionKind::Comma ||
        e.kind == ExpressionKind::MemberPointerAccess ||
        e.kind == ExpressionKind::VectorElement ||
        e.kind == ExpressionKind::Elementwise)
        return {*home, e.payload.sequenced.right};
    return {*home, e.of(ExpressionKind::Binary).binary.right};
}

bool Expression::measures_after_bounds() const
{
    return home->expressions[slot].of(ExpressionKind::Comma).sequenced.of_size;
}

VectorOperator Expression::vector_operator() const
{
    return home->expressions[slot]
        .of(ExpressionKind::VectorOperation)
        .vector.op;
}

bool Expression::is_logical_and() const
{
    return home->expressions[slot].of(ExpressionKind::Logical).sequenced.and_;
}

Expression Expression::condition() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::Conditional)
                       .choice.condition};
}

Optional<Expression> Expression::common_operand() const
{
    auto choice =
        home->expressions[slot].of(ExpressionKind::Conditional).choice;
    if (!choice.omitted)
        return none_value;
    return Expression(*home, choice.common);
}

Expression Expression::if_true() const
{
    return {
        *home,
        home->expressions[slot].of(ExpressionKind::Conditional).choice.if_true};
}

Expression Expression::if_false() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::Conditional)
                       .choice.if_false};
}

Expression Expression::assigned_object() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::Assignment)
                       .assignment.object};
}

Expression Expression::assigned_operand() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::Assignment)
                       .assignment.operand};
}

Expression Expression::assigned_value() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::Assignment)
                       .assignment.value};
}

Optional<BinaryOperator> Expression::compound_operator() const
{
    const auto &a =
        home->expressions[slot].of(ExpressionKind::Assignment).assignment;
    if (!a.compound)
        return none_value;
    return a.op;
}

ConversionKind Expression::conversion() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Conversion)
        .conversion.conversion;
}

WrittenCast Expression::written_cast() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Conversion)
        .conversion.written;
}

Optional<uint32_t> Expression::written_clauses() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if ((record.kind != ExpressionKind::Construct &&
         record.kind != ExpressionKind::Aggregate) ||
        record.payload.call.written != WrittenCast::Braced)
        return none_value;
    return record.payload.call.clauses;
}

WrittenCast Expression::written_construction() const
{
    return home->expressions[slot].of(ExpressionKind::Construct).call.written;
}

bool Expression::written_of_one() const
{
    return home->expressions[slot].of(ExpressionKind::Construct).call.clauses ==
           1;
}

Function Expression::called() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if (record.kind == ExpressionKind::MemberCall ||
        record.kind == ExpressionKind::Construct)
        return {*home, record.payload.call.function};
    return {*home, record.of(ExpressionKind::Call).call.function};
}

Expression Expression::callee() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::IndirectCall)
                       .call_through.callee};
}

FunctionType Expression::callee_type() const
{
    /* ([expr.mptr.oper]/6: a member function through a pointer to member) */
    Type type = callee().type();
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    else if (auto block = type.as_block_pointer())
        type = *block;
    return *type.as_function_type();
}

/* a Call's or an IndirectCall's arguments */
static Run<ExpressionIndex> call_arguments(const Storage &home,
                                           ExpressionIndex slot)
{
    const Storage::ExpressionRecord &record = home.expressions[slot];
    if (record.kind == ExpressionKind::IndirectCall)
        return record.payload.call_through.arguments;
    if (record.kind == ExpressionKind::VectorOperation)
        return record.payload.vector.operands;
    if (record.kind == ExpressionKind::MemberCall ||
        record.kind == ExpressionKind::Construct ||
        record.kind == ExpressionKind::Aggregate ||
        record.kind == ExpressionKind::BracedList ||
        record.kind == ExpressionKind::Await)
        return record.payload.call.arguments;
    return record.of(ExpressionKind::Call).call.arguments;
}

/* a MemberCall's object pointer comes first in its run */
static uint32_t arguments_after_object(const Storage &home,
                                       ExpressionIndex slot)
{
    if (home.expressions[slot].kind == ExpressionKind::MemberCall)
        return 1;
    return 0;
}

uint32_t Expression::argument_count() const
{
    return call_arguments(*home, slot).count -
           arguments_after_object(*home, slot);
}

Expression Expression::argument(uint32_t i) const
{
    Run<ExpressionIndex> arguments = call_arguments(*home, slot);
    i += arguments_after_object(*home, slot);
    check_element(i < arguments.count);
    return {*home, home->expression_lists[arguments.first.after(i)]};
}

CoroutineValue Expression::coroutine_value() const
{
    return home->expressions[slot].of(ExpressionKind::Assigned).coroutine;
}

DesignatedElement Expression::designator() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Designated)
        .designated.element;
}

uint8_t Expression::dependent_operator() const
{
    return home->expressions[slot].of(ExpressionKind::Dependent).dependent.op;
}

bool Expression::is_decay_copy() const
{
    if (kind() != ExpressionKind::Dependent ||
        dependent_form() != DependentForm::Construct)
        return false;
    auto written = static_cast<DependentConstruct>(dependent_operator());
    return written == DependentConstruct::DecayCopy ||
           written == DependentConstruct::BracedDecayCopy;
}

TemplateParameterPosition Expression::template_parameter() const
{
    return TemplateParameterPosition::unpacked(
        home->expressions[slot]
            .of(ExpressionKind::TemplateParameterValue)
            .parameter.position);
}

bool Expression::names_reference_parameter() const
{
    return kind() == ExpressionKind::TemplateParameterValue &&
           home->expressions[slot]
               .of(ExpressionKind::TemplateParameterValue)
               .parameter.reference;
}

Type Expression::dependent_named() const
{
    const auto &record = home->expressions[slot];
    if (record.kind == ExpressionKind::DependentMember)
        return Type::bound(*home, record.payload.member_name.named);
    return Type::bound(
        *home, record.of(ExpressionKind::DependentScopeName).scoped.named);
}

Type Expression::scoped_qualifier() const
{
    return dependent_named().as_dependent_name()->qualifier;
}

WrittenAlias Expression::scoped_alias() const
{
    const auto &scoped =
        home->expressions[slot].of(ExpressionKind::DependentScopeName).scoped;
    if (scoped.alias_template)
        return {.template_id = scoped.alias.id,
                .members = scoped.alias_members};
    return {.name = scoped.alias.name, .members = scoped.alias_members};
}

Type Expression::written_variable_type() const
{
    return Type::bound(*home, home->expressions[slot]
                                  .of(ExpressionKind::VariableTemplateId)
                                  .scoped.named);
}

WrittenQualifier Expression::written_qualifier() const
{
    const auto &record = home->expressions[slot];
    if (kind() == ExpressionKind::UnresolvedName)
        return record.of(ExpressionKind::UnresolvedName).unresolved.written;
    if (record.kind == ExpressionKind::DependentMember)
        return record.payload.member_name.written;
    if (record.kind == ExpressionKind::OverloadSet)
        return record.payload.overloads.written;
    return record.of(kind()).scoped.written;
}

FunctionParameters Expression::requirement_parameters() const
{
    const auto &r = home->expressions[slot].of(ExpressionKind::Requires);
    return {.first = r.requires_.parameters,
            .count = r.requires_.parameter_count};
}

bool Expression::requirement_in_signature() const
{
    return home->expressions[slot]
               .of(ExpressionKind::Requires)
               .requires_.in_signature != 0;
}

Scope Expression::requirement_scope() const
{
    return {
        *home,
        home->expressions[slot].of(ExpressionKind::Requires).requires_.scope};
}

bool Expression::requirement_implied() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Requirement)
        .requirement.implied;
}

bool Expression::is_implied_requirement() const
{
    if (kind() != ExpressionKind::Requires)
        return false;
    uint32_t written = 0;
    for (Expression requirement : operands())
        if (!requirement.requirement_implied())
            written++;
    return written == 0;
}

RequirementKind Expression::requirement_kind() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Requirement)
        .requirement.kind;
}

Type Expression::requirement_type() const
{
    return Type::bound(*home, home->expressions[slot]
                                  .of(ExpressionKind::Requirement)
                                  .requirement.type);
}

Expression Expression::requirement_expression() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::Requirement)
                       .requirement.expression};
}

bool Expression::requirement_noexcept() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Requirement)
        .requirement.noexcept_;
}

Optional<Expression> Expression::requirement_constraint() const
{
    const auto &r = home->expressions[slot].of(ExpressionKind::Requirement);
    if (!r.requirement.constrained)
        return none_value;
    return Expression(*home, r.requirement.constraint);
}

SpecializationIndex Expression::written_variable() const
{
    return *written_variable_type().as_dependent_specialization();
}

bool Expression::names_builtin() const
{
    return home->expressions[slot]
        .of(ExpressionKind::UnresolvedName)
        .unresolved.builtin;
}

Name Expression::unresolved_name() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if (record.kind == ExpressionKind::DependentMember ||
        record.kind == ExpressionKind::DependentScopeName)
        return dependent_named().as_dependent_name()->name;
    if (record.kind == ExpressionKind::OverloadSet)
        return overload(0).name();
    return record.of(ExpressionKind::UnresolvedName).unresolved.name;
}

int8_t Expression::unordered_value() const
{
    return home->expressions[slot].of(ExpressionKind::Binary).binary.unordered;
}

uint32_t Expression::overload_count() const
{
    return home->expressions[slot]
        .of(ExpressionKind::OverloadSet)
        .overloads.candidates.count;
}

Declaration Expression::overload(uint32_t i) const
{
    const auto &overloads =
        home->expressions[slot].of(ExpressionKind::OverloadSet).overloads;
    return {*home, home->variable_lists[overloads.candidates.first.after(i)]};
}

Optional<SpecializationIndex> Expression::overload_arguments() const
{
    return home->expressions[slot]
        .of(ExpressionKind::OverloadSet)
        .overloads.arguments;
}

bool Expression::overloads_of_object() const
{
    return home->expressions[slot]
        .of(ExpressionKind::OverloadSet)
        .overloads.of_object;
}

bool Expression::overload_address() const
{
    return home->expressions[slot]
        .of(ExpressionKind::OverloadSet)
        .overloads.address;
}

LookupPoint Expression::operator_lookup_point() const
{
    const auto &written =
        home->expressions[slot].of(ExpressionKind::Dependent).dependent;
    return {.scope = {*home, written.scope}, .before = written.before};
}

Scope Expression::unresolved_scope() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::UnresolvedName)
                       .unresolved.scope};
}

DeclarationIndex Expression::unresolved_before() const
{
    return home->expressions[slot]
        .of(ExpressionKind::UnresolvedName)
        .unresolved.before;
}

Optional<Function> Expression::only_function() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if (record.kind == ExpressionKind::DependentScopeName)
        return handle<Function>(*home, record.payload.scoped.only);
    return handle<Function>(
        *home, record.of(ExpressionKind::UnresolvedName).unresolved.only);
}

NewForm Expression::new_form() const
{
    return home->expressions[slot].of(ExpressionKind::New).allocating.form;
}

Optional<Expression> Expression::element_count() const
{
    if (!new_form().counted)
        return none_value;
    return operand(0);
}

Optional<Expression> Expression::object_initializer() const
{
    NewForm form = new_form();
    if (!form.initialized)
        return none_value;
    return operand(static_cast<uint32_t>(form.counted));
}

uint32_t Expression::placement_start() const
{
    NewForm form = new_form();
    return static_cast<uint32_t>(form.counted) +
           static_cast<uint32_t>(form.initialized);
}

Function Expression::allocation_function() const
{
    const auto &made =
        home->expressions[slot].of(ExpressionKind::New).allocating;
    return {*home, made.allocation};
}

Function Expression::deallocation_function() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    if (record.kind == ExpressionKind::New)
        return {*home, record.payload.allocating.deallocation};
    return {*home, record.of(ExpressionKind::Delete).deallocating.deallocation};
}

DeleteForm Expression::delete_form() const
{
    return home->expressions[slot].of(ExpressionKind::Delete).deallocating.form;
}

Type Expression::deleted_type() const
{
    return Type::bound(
        *home,
        home->expressions[slot].of(ExpressionKind::Delete).deallocating.object);
}

Type Expression::destroyed_type() const
{
    return Type::bound(
        *home,
        home->expressions[slot].of(ExpressionKind::Destroy).destroying.named);
}

bool Expression::destroys_dependent() const
{
    /* (the class template's own class, [temp.dep.type]/1) */
    auto c = destroyed_type().as_class();
    return destroyed_type().is_dependent() || operand().is_type_dependent() ||
           (c && c->is_pattern());
}

bool Expression::destroys_virtually() const
{
    return home->expressions[slot]
        .of(ExpressionKind::Destroy)
        .destroying.virtual_;
}

Class Expression::lambda_type() const
{
    return *Declaration(*home, home->expressions[slot]
                                   .of(ExpressionKind::Lambda)
                                   .call.function)
                .as_class();
}

Optional<Expression> Expression::thrown() const
{
    const auto &throwing =
        home->expressions[slot].of(ExpressionKind::Throw).throwing;
    if (!throwing.given)
        return none_value;
    return Expression(*home, throwing.operand);
}

Type Expression::identified_type() const
{
    return Type::bound(
        *home,
        home->expressions[slot].of(ExpressionKind::TypeId).identified.type);
}

Optional<Expression> Expression::identified_object() const
{
    const auto &asked =
        home->expressions[slot].of(ExpressionKind::TypeId).identified;
    if (!asked.of_expression)
        return none_value;
    return Expression(*home, asked.operand);
}

bool Expression::identifies_dynamic_type() const
{
    return home->expressions[slot]
        .of(ExpressionKind::TypeId)
        .identified.evaluated;
}

bool Expression::identifies_guid() const
{
    return home->expressions[slot].of(ExpressionKind::TypeId).identified.guid;
}

Expression Expression::dependent_object() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::DependentMember)
                       .member_name.object};
}

bool Expression::is_dependent_arrow() const
{
    return home->expressions[slot]
        .of(ExpressionKind::DependentMember)
        .member_name.arrow;
}

bool Expression::is_value_dependent() const
{
    switch (kind()) {
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
        return true;
    /* (one of a template is made again by each instantiation, which has
       its variables) */
    case ExpressionKind::StatementExpression:
        return home->expressions[slot].payload.block.templated;
    default:
        break;
    }
    if (is_type_dependent())
        return true;
    /* [temp.dep.constexpr]/2: what the expression names */
    if (auto named = declaration()) {
        /* "it names a static member function that is a dependent member of
           the current instantiation" ([impl.clang]: any member function,
           its body being the pattern's) */
        if (auto function = named->as_function();
            function && function->member_of() &&
            function->scope().is_templated())
            return true;
        if (auto variable = named->as_variable()) {
            if (variable->constant_state() == ConstantState::Dependent)
                return true;
            /* "it names a static data member that is a dependent member of
               the current instantiation and is not initialized in a
               member-declarator" */
            if (variable->scope().kind() == ScopeKind::Class &&
                !variable->initializer() && variable->scope().is_templated())
                return true;
        }
    }
    switch (kind()) {
    /* "sizeof unary-expression", "sizeof ( type-id )", "alignof (
       type-id )" of a type-dependent expression or dependent type */
    case ExpressionKind::SizeOf:
        if (counted_pack())
            return false;
        return counts_pack() || measured_type().is_instantiation_dependent();
    /* [temp.dep.constexpr]/2.2: an enumerator of a template's definition
       (its enumeration is another in each instantiation; a body's own by its
       value, which may depend on no parameter) */
    case ExpressionKind::Enumerator:
        return named().as_enumerator()->is_dependent() ||
               (!named().scope().is_block() && named().is_pattern());
    /* [temp.dep.constexpr] ([impl.clang]): a type trait of a dependent
       type */
    case ExpressionKind::TypeTrait: {
        bool dependent = trait_operand().has_value();
        for (uint32_t i = 0; i < trait_arity(); i++)
            dependent =
                dependent || trait_argument(i).is_instantiation_dependent();
        return dependent;
    }
    /* /2: or it calls a function whose exception specification is
       value-dependent */
    case ExpressionKind::BlockLiteral:
        return operand().is_value_dependent();
    case ExpressionKind::Noexcept:
        /* ([impl.clang]: typeid of a type never throws) */
        if (operand().kind() == ExpressionKind::TypeId &&
            !operand().identifies_guid() && !operand().identified_object())
            return false;
        return operand().is_value_dependent() ||
               operand().has_dependent_exception();
    /* /5: "An expression of the form & cast-expression is also
       value-dependent if evaluating cast-expression as a core constant
       expression succeeds and the result of the evaluation refers to a
       templated entity that is an object with static or thread storage
       duration or a member function" */
    case ExpressionKind::AddressOf:
        if (auto named = operand().declaration())
            if (auto variable = named->as_variable();
                variable &&
                variable->storage_duration() != StorageDuration::Automatic &&
                variable->scope().is_templated())
                return true;
        break;
    /* ([impl.clang]) an unevaluated operand */
    case ExpressionKind::ConstantProbe:
        return operand().is_value_dependent();
    /* [ext:gnu_offsetof]: the class's layout is the value, also where the
       member of the current instantiation is not dependent */
    case ExpressionKind::OffsetOf:
        return operand().is_value_dependent() ||
               operand()
                   .designated_object()
                   .type()
                   .is_instantiation_dependent();
    /* (its third operand, the value stored, has the other two in it) */
    case ExpressionKind::Assignment:
        return assigned_object().is_value_dependent() ||
               assigned_operand().is_value_dependent();
    case ExpressionKind::New:
        if (new_form().dependent)
            return true;
        break;
    case ExpressionKind::Delete:
        return delete_form().dependent;
    case ExpressionKind::Destroy:
        return destroys_dependent();
    case ExpressionKind::TypeId:
        if (auto operand = identified_object())
            return operand->is_type_dependent();
        return identified_type().is_dependent();
    default:
        break;
    }
    /* /1: "if any subexpression is value-dependent" */
    for (Expression operand : operands())
        if (operand.is_value_dependent())
            return true;
    return false;
}

bool Expression::is_implicit_construction() const
{
    return home->expressions[slot].implicit_construction;
}

bool Expression::from_parentheses() const
{
    return home->expressions[slot].parenthesized_aggregate;
}

bool Expression::is_written_object() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    return (record.kind == ExpressionKind::Aggregate ||
            record.kind == ExpressionKind::Conditional ||
            record.kind == ExpressionKind::Dependent) &&
           record.array_element;
}

bool Expression::lists_two_pointers() const
{
    if (argument_count() != 2 || argument(1).kind() != ExpressionKind::Literal)
        return false;
    uint32_t pointers = 0;
    for (Declaration d : type().as_class()->members())
        if (auto member = d.as_data_member();
            member && member->type().as_pointer())
            pointers++;
    return pointers == 2 && argument(1).type().is_integral();
}

bool Expression::is_assigning_call() const
{
    return home->expressions[slot].operator_syntax;
}

bool Expression::is_subscript() const
{
    return home->expressions[slot].operator_syntax;
}

Optional<Expression> Expression::subscripted_array() const
{
    /* (not (+a)[0], of a pointer) */
    if (!is_array_element() || operand().kind() != ExpressionKind::Binary)
        return none_value;
    for (Expression side : {operand().left(), operand().right()})
        if (side.kind() == ExpressionKind::Conversion &&
            side.conversion() == ConversionKind::ArrayToPointer)
            return side.operand();
    return none_value;
}

bool Expression::is_array_element() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    return record.kind == ExpressionKind::Indirection && record.array_element;
}

bool Expression::involves_template_parameter() const
{
    if (is_value_dependent())
        return true;
    if (kind() == ExpressionKind::SizeOf)
        if (auto measured = measured_operand())
            return measured->involves_template_parameter();
    if (kind() == ExpressionKind::Noexcept)
        return operand().involves_template_parameter();
    bool any = false;
    for (Expression e : operands())
        any = any || e.involves_template_parameter();
    return any;
}

bool Expression::written_as_operator() const
{
    return home->expressions[slot].operator_syntax;
}

bool Expression::from_rewritten_operator() const
{
    return home->expressions[slot].rewritten_operator;
}

bool Expression::is_qualified_call() const
{
    return home->expressions[slot].qualified_call;
}

bool Expression::is_omissible_allocation() const
{
    return kind() == ExpressionKind::Call &&
           home->expressions[slot].implicit_construction;
}

bool Expression::has_dependent_exception() const
{
    if ((kind() == ExpressionKind::Call ||
         kind() == ExpressionKind::MemberCall ||
         kind() == ExpressionKind::Construct) &&
        called().parameters().exception_state() == ExceptionState::Dependent)
        return true;
    bool dependent = false;
    for (Expression operand : operands())
        dependent = dependent || operand.has_dependent_exception();
    return dependent;
}

Expression Expression::object_pointer() const
{
    Run<ExpressionIndex> arguments =
        home->expressions[slot].of(ExpressionKind::MemberCall).call.arguments;
    return {*home, home->expression_lists[arguments.first]};
}

StatementKind Statement::kind() const
{
    return home->statements[slot].kind;
}

Location Statement::where() const
{
    return home->statements[slot].where;
}

Location Statement::block_end() const
{
    return home->statements[slot].payload.block.end;
}

Optional<Expression> Statement::operand() const
{
    return handle<Expression>(
        *home, home->statements[slot]
                   .of(StatementKind::Return, StatementKind::Expression,
                       StatementKind::ComputedGoto, StatementKind::Assume)
                   .operand);
}

/* (a loop's or a switch's: the record is one of those kinds) */
static const Storage::StatementRecord::Payload::Loop &
loop_of(const Storage::StatementRecord &s)
{
    switch (s.kind) {
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::Switch:
        return s.payload.loop;
    default:
        VBUG("a statement's loop read of another kind");
    }
}

Optional<Statement> Statement::init_statement() const
{
    const Storage::StatementRecord &s = home->statements[slot];
    if (s.kind == StatementKind::If)
        return handle<Statement>(*home, s.of(StatementKind::If).selection.init);
    if (s.condition_declared)
        return none_value;
    return handle<Statement>(*home, loop_of(s).init);
}

Optional<Statement> Statement::condition_declaration() const
{
    const Storage::StatementRecord &s = home->statements[slot];
    if (s.kind == StatementKind::If || !s.condition_declared)
        return none_value;
    return handle<Statement>(*home, loop_of(s).init);
}

Optional<Expression> Statement::loop_condition() const
{
    return handle<Expression>(*home, loop_of(home->statements[slot]).condition);
}

Statement Statement::body() const
{
    const Storage::StatementRecord &s = home->statements[slot];
    if (s.kind == StatementKind::RangeFor)
        return {*home, s.payload.ranged.body};
    if (s.kind == StatementKind::Try)
        return {*home, s.payload.guarded.body};
    if (s.kind == StatementKind::Handler)
        return {*home, s.payload.handling.body};
    return {*home, loop_of(s).body};
}

uint32_t Statement::handler_count() const
{
    return home->statements[slot].of(StatementKind::Try).guarded.handlers.count;
}

Statement Statement::handler(uint32_t i) const
{
    Run<StatementIndex> handlers =
        home->statements[slot].of(StatementKind::Try).guarded.handlers;
    check_element(i < handlers.count);
    return {*home, home->statement_lists[handlers.first.after(i)]};
}

Optional<Type> Statement::caught_type() const
{
    const auto &h = home->statements[slot].of(StatementKind::Handler).handling;
    if (h.type.form == TypeForm::Fundamental &&
        h.type.which() == FundamentalType::None)
        return none_value;
    return Type::bound(*home, h.type);
}

Optional<Variable> Statement::caught_variable() const
{
    return handle<Variable>(
        *home,
        home->statements[slot].of(StatementKind::Handler).handling.variable);
}

Optional<Expression> Statement::increment() const
{
    return handle<Expression>(*home, loop_of(home->statements[slot]).increment);
}

bool Statement::is_default() const
{
    return !home->statements[slot].of(StatementKind::Case).labeled.value;
}

Optional<Expression> Statement::case_expression() const
{
    return handle<Expression>(
        *home, home->statements[slot].of(StatementKind::Case).labeled.value);
}

Optional<Expression> Statement::case_last_expression() const
{
    return handle<Expression>(
        *home, home->statements[slot].of(StatementKind::Case).labeled.last);
}

/* (a dependent one has no value yet) */
static Optional<ConstantValue> literal_value(Optional<Expression> e)
{
    if (!e || e->kind() != ExpressionKind::Literal)
        return none_value;
    return e->value();
}

Optional<ConstantValue> Statement::case_value() const
{
    return literal_value(case_expression());
}

Optional<ConstantValue> Statement::case_last() const
{
    return literal_value(case_last_expression());
}

Statement Statement::labeled() const
{
    const Storage::StatementRecord &s = home->statements[slot];
    if (s.kind == StatementKind::Case)
        return {*home, s.payload.labeled.statement};
    return {*home, *s.of(StatementKind::Label, StatementKind::LocalLabel,
                         StatementKind::Label)
                        .marked.statement};
}

Assembly Statement::assembly() const
{
    return {*home, home->statements[slot].of(StatementKind::Assembly).assembly};
}

AssemblyForm Assembly::form() const
{
    return home->assemblies[slot].form;
}

uint32_t Assembly::part_count() const
{
    return home->assemblies[slot].count;
}

AssemblyPart Assembly::part(uint32_t i) const
{
    const Storage::AssemblyRecord &whole = home->assemblies[slot];
    check_element(i < whole.count);
    const Storage::AssemblyPartRecord &part =
        home->assembly_parts[whole.first.after(i)];
    return {.kind = part.kind,
            .name = part.name,
            .constraint = part.constraint,
            .operand = handle<Expression>(*home, part.operand),
            .label = handle<Label>(*home, part.label)};
}

Label Statement::label() const
{
    return {*home, home->statements[slot]
                       .of(StatementKind::Label, StatementKind::LocalLabel,
                           StatementKind::Goto)
                       .marked.label};
}

Expression Statement::range() const
{
    return {*home,
            home->statements[slot].of(StatementKind::RangeFor).ranged.range};
}

bool Statement::range_awaits() const
{
    const Storage::StatementRecord &s = home->statements[slot];
    return s.kind == StatementKind::RangeFor && s.awaits;
}

Variable Statement::range_variable() const
{
    return {*home,
            home->statements[slot].of(StatementKind::RangeFor).ranged.variable};
}

Type Statement::range_declared_type() const
{
    return Expression(*home, home->statements[slot]
                                 .of(StatementKind::RangeFor)
                                 .ranged.declared)
        .type();
}

Name Label::name() const
{
    return home->labels[slot].name;
}

Location Label::where() const
{
    return home->labels[slot].where;
}

Optional<Scope> Label::scope() const
{
    return handle<Scope>(*home, home->labels[slot].scope);
}

DeclarationIndex Label::declared_before() const
{
    return *home->labels[slot].before;
}

bool Label::address_taken() const
{
    return home->labels[slot].address_taken;
}

Expression Statement::condition() const
{
    return {*home,
            home->statements[slot].of(StatementKind::If).selection.condition};
}

Expression Statement::assertion() const
{
    return {*home, home->statements[slot]
                       .of(StatementKind::StaticAssert)
                       .assertion.condition};
}

uint32_t Statement::assertion_written() const
{
    return home->statements[slot]
        .of(StatementKind::StaticAssert)
        .assertion.written;
}

Statement Statement::then_statement() const
{
    return {*home, home->statements[slot].of(StatementKind::If).selection.then};
}

Likelihood Statement::likelihood() const
{
    const Storage::StatementRecord &s = home->statements[slot];
    if (s.kind != StatementKind::If)
        return Likelihood::Unknown;
    return s.likelihood;
}

bool Statement::is_musttail() const
{
    return home->statements[slot].tail;
}

bool Statement::is_constexpr_if() const
{
    const auto &record = home->statements[slot];
    return record.kind == StatementKind::If && record.constant;
}

bool Statement::is_consteval_if() const
{
    const auto &record = home->statements[slot];
    return record.kind == StatementKind::If && record.consteval_;
}

Optional<Statement> Statement::else_statement() const
{
    return handle<Statement>(
        *home,
        home->statements[slot].of(StatementKind::If).selection.otherwise);
}

uint32_t Statement::statement_count() const
{
    return home->statements[slot]
        .of(StatementKind::Compound)
        .block.statements.count;
}

uint32_t Statement::variable_count() const
{
    return home->statements[slot]
        .of(StatementKind::Declaration)
        .declared.variables.count;
}

Optional<Declaration> Statement::declared_type() const
{
    auto type =
        home->statements[slot].of(StatementKind::Declaration).declared.type;
    if (!type)
        return none_value;
    return Declaration(*home, *type);
}

Variable Statement::variable(uint32_t i) const
{
    Run<DeclarationIndex> variables = home->statements[slot]
                                          .of(StatementKind::Declaration)
                                          .declared.variables;
    check_element(i < variables.count);
    return {*home, home->variable_lists[variables.first.after(i)]};
}

Statement Statement::statement(uint32_t i) const
{
    Run<StatementIndex> statements =
        home->statements[slot].of(StatementKind::Compound).block.statements;
    check_element(i < statements.count);
    return {*home, home->statement_lists[statements.first.after(i)]};
}

Location Declaration::where() const
{
    return home->declarations[slot].where;
}

bool Declaration::hack_before(Declaration entity) const
{
    if (!home->declarations.hack_apart(slot, entity.index()))
        return slot.precedes(entity.index());
    return as_class()->members().encloses(entity.scope());
}

bool Declaration::is_defined() const
{
    const Storage::DeclarationRecord &record = home->declarations[slot];
    if (home->watch && record.defined &&
        record.detail.kind() == DeclarationKind::Class) [[unlikely]]
        tell_defined_asked();
    if ((home->watch || home->found_undefined) && !record.defined &&
        record.detail.kind() == DeclarationKind::Class) [[unlikely]]
        tell_undefined_asked();
    if (hack_sema && record.detail.kind() == DeclarationKind::Class) {
        /* (one that another thread is completing is whole when that is done) */
        const ClassRecordIndex c = record.detail.class_record();
        const Instantiation state = home->classes[c].instantiation;
        if (state != Instantiation::NotBegun && state != Instantiation::Used && !hack_settled[c.hashed() - 1])
            (void)hack_wait(hack_key(HackKind::Class, slot.hashed()));
    }
    return record.defined;
}

void Declaration::tell_undefined_asked() const
{
    if (home->watch)
        (*home->watch)
            .lacks(
                {.kind = PrefixSearched::Kind::Definition, .of = slot.hashed()},
                UINT32_MAX);
    if (home->found_undefined)
        (*home->found_undefined).append(slot);
}

void Declaration::tell_defined_asked() const
{
    (*home->watch).asks_defined(watched(), made_from().watched());
}

PrefixEntity Declaration::watched() const
{
    return {.number = slot.hashed(), .token = where().token_number()};
}

Declaration Declaration::made_from() const
{
    Declaration from = *this;
    while (auto pattern = from.instantiated_from())
        from = *pattern;
    return from;
}

Optional<Namespace> Declaration::as_namespace() const
{
    if (kind() != DeclarationKind::Namespace)
        return none_value;
    return Namespace(*home, slot);
}

const auto &DataMember::record() const
{
    return home->variables[home->declarations[slot].detail.variable_record()];
}

Type Function::declared_return_type() const
{
    if (auto declared = rare().declared_return)
        return Type::bound(*home, *declared);
    return return_type();
}

bool Function::deduces_return() const
{
    return !record().return_known && declared_return_type().has_placeholder();
}

bool Function::has_undeduced_return() const
{
    return !rare().declared_return && return_type().has_placeholder();
}

/* `scope` is the function parameter scope of an instantiation's body (in
   the template's scope) */
static bool instantiated_body(Scope scope)
{
    if (scope.kind() != ScopeKind::FunctionParameters)
        return false;
    auto f = scope.function();
    return f && (f->specialization() || f->instantiated_from());
}

/* `scope` is the member region of a closure type made again with arguments
   that are known, in whatever template it is named ([temp.alias]/2) */
static bool known_closure(Scope scope)
{
    if (scope.kind() != ScopeKind::Class)
        return false;
    auto c = scope.owner()->as_class();
    return c && c->is_closure() && c->closure()->is_known();
}

bool Function::is_templated() const
{
    /* (but for a specialization a class template keeps, [temp.expl.spec]
       /2) */
    bool kept = explicitly() == Explicitly::Specialized && specialization() &&
                specialization()->of().scope().kind() == ScopeKind::Class &&
                Declaration(*specialization()->of().scope().owner()->as_class())
                    .is_pattern();
    if (!kept && (specialization() || instantiated_from()))
        return false;
    if (!home->scopes[scope().index()].in_template_parameters)
        return false;
    for (Optional<Scope> s = scope(); s; s = s->enclosing()) {
        ScopeKind kind = s->kind();
        if (kind == ScopeKind::TemplateParameters)
            return true;
        if (kind == ScopeKind::FunctionParameters && instantiated_body(*s))
            return false;
        if (kind == ScopeKind::Class && known_closure(*s))
            return false;
        auto owner = s->owner();
        if (!owner)
            continue;
        if (auto c = owner->as_class();
            c && (c->specialization() || Declaration(*c).instantiated_from()))
            return false;
    }
    return false;
}

Type Variable::declared_type() const
{
    if (auto written = record().placeholder)
        return Type::bound(*home, *written);
    return type();
}

Type Function::return_type() const
{
    return Type::bound(*home, record().return_type);
}

ParameterList Function::definition_parameters() const
{
    return {*home, record().definition_parameters};
}

Optional<Scope> Function::parameter_scope() const
{
    return handle<Scope>(*home, record().parameter_scope);
}

Optional<Scope> Function::declarator_scope() const
{
    return handle<Scope>(*home, record().definition_parameters.scope);
}

Parameter ParameterList::Iterator::operator*() const
{
    const ParameterRecord &stored = home->parameters[at];
    Parameter parameter{.type = Type::bound(*home, stored.type),
                        .where = stored.where,
                        .name = stored.name,
                        .has_default = stored.has_default,
                        .default_refused = stored.default_refused,
                        .object_size = stored.object_size,
                        .alias_alignment = stored.alias_alignment,
                        .written_by_alias = stored.written_by_alias,
                        .adjustment = stored.adjustment,
                        .explicit_object = stored.explicit_object,
                        .lifetimebound = stored.lifetimebound,
                        .alignment = stored.alignment,
                        .null_argument = stored.null_argument};
    if (stored.default_argument)
        parameter.default_argument =
            Expression(*home, *stored.default_argument);
    return parameter;
}

Type ParameterList::allowed_exception(uint32_t i) const
{
    Run<StoredType> run = list.allowed_exceptions;
    return Type::bound(*home, home->listed_types[run.first.after(i)]);
}

ExceptionState ParameterList::exception_state() const
{
    if (!list.exception)
        return ExceptionState::Known;
    ExceptionState state = home->exception_specifications[*list.exception].state;
    if (hack_sema && state == ExceptionState::Finding && hack_wait(hack_key(HackKind::Exception, (*list.exception).hashed())))
        state = home->exception_specifications[*list.exception].state;
    return state;
}

bool ParameterList::non_throwing() const
{
    if (!list.exception)
        return list.non_throwing;
    const ExceptionSpecification &found =
        home->exception_specifications[*list.exception];
    if (!exception_state_usable(found.state))
        VBUG("an exception specification read before it is known");
    return found.non_throwing;
}

Expression ParameterList::dependent_exception() const
{
    return {*home, *home->exception_specifications[*list.exception].expression};
}

Optional<Scope> ParameterList::declarator_scope() const
{
    return handle<Scope>(*home, list.scope);
}

uint32_t ParameterList::required() const
{
    uint32_t n = list.count;
    while (n && home->parameters[list.first.after(n - 1)].has_default)
        n--;
    return n;
}

bool ParameterList::needs_no_argument() const
{
    uint32_t before_defaults = required();
    uint32_t i = 0;
    uint32_t needed = 0;
    for (Parameter parameter : *this)
        if (i++ < before_defaults && !parameter.type.as_pack_expansion())
            needed++;
    return needed == 0;
}

bool ParameterList::same_as(ParameterList b) const
{
    return list.object_cv == b.list.object_cv &&
           list.object_ref == b.list.object_ref && same_types(b);
}

bool ParameterList::same_conditions(ParameterList b) const
{
    Optional<EnableIfIndex> mine = list.conditions;
    Optional<EnableIfIndex> other = b.list.conditions;
    while (mine && other) {
        const EnableIf &one = home->enable_ifs[*mine];
        const EnableIf &two = home->enable_ifs[*other];
        if (!(one.same == two.same))
            return false;
        mine = one.next;
        other = two.next;
    }
    return !mine && !other;
}

bool ParameterList::same_types(ParameterList b) const
{
    const ParameterList &a = *this;
    if (a.list.count != b.list.count || a.list.variadic != b.list.variadic ||
        !a.same_conditions(b))
        return false;
    ParameterList::Iterator other = b.begin();
    for (Parameter parameter : a) {
        /* [dcl.fct]/5: the parameter-type-list, top-level cv deleted */
        /* [ext:gnu_attributes]: functions that differ in it are
           overloads */
        if (!(parameter.type.unqualified() == (*other).type.unqualified()) ||
            parameter.object_size != (*other).object_size ||
            parameter.explicit_object != (*other).explicit_object)
            return false;
        ++other;
    }
    return true;
}

Optional<Statement> Function::body() const
{
    return handle<Statement>(*home, record().body);
}

bool Function::is_befriended_pattern() const
{
    return record().befriended_pattern;
}

Optional<Class> Function::member_of() const
{
    /* [temp.mem]/1: a member function template's pattern is in its
       parameters' region, within the class */
    if (record().befriended_pattern)
        return none_value;
    Scope region = scope();
    if (region.is_template_parameters() && region.enclosing())
        region = *region.enclosing();
    auto owner = region.owner();
    if (!owner)
        return none_value;
    return owner->as_class();
}

CvQualifiers Function::object_qualifiers() const
{
    return record().parameters.object_cv;
}

RefQualifier Function::ref_qualifier() const
{
    return record().parameters.object_ref;
}

Optional<const SymbolAttributes &> Declaration::kept_attributes() const
{
    const DeclarationDetail &detail = home->declarations[slot].detail;
    Optional<SymbolAttributesIndex> asked;
    if (kind() == DeclarationKind::Function)
        asked = as_function()->rare().symbol;
    else if (kind() == DeclarationKind::Variable ||
             kind() == DeclarationKind::DataMember ||
             kind() == DeclarationKind::TypeAlias)
        asked = home->variables[detail.variable_record()].symbol;
    else if (kind() == DeclarationKind::Class)
        asked = home->classes[detail.class_record()].attributes;
    else if (kind() == DeclarationKind::Enumeration)
        asked = home->enumerations[detail.enumeration_record()].attributes;
    else if (kind() == DeclarationKind::Enumerator)
        asked = home->enumerators[detail.enumerator_record()].attributes;
    else if (kind() == DeclarationKind::Namespace)
        asked = home->namespaces[detail.namespace_record()].attributes;
    else if (kind() == DeclarationKind::Template)
        asked = home->templates[detail.template_record()].attributes;
    if (!asked)
        return none_value;
    return home->symbol_attributes[*asked];
}

SymbolAttributes Declaration::symbol_attributes() const
{
    if (auto kept = kept_attributes())
        return *kept;
    return {};
}

bool Declaration::asks(SymbolRequest request) const
{
    if (auto own = kept_attributes(); own && own->asks(request))
        return true;
    if (auto from = instantiated_from())
        if (auto theirs = from->kept_attributes())
            return theirs->asks(request);
    return false;
}

bool Declaration::is_plain_variable() const
{
    if (kind() != DeclarationKind::Variable &&
        kind() != DeclarationKind::DataMember)
        return false;
    const Storage::VariableRecord &record =
        home->variables[home->declarations[slot].detail.variable_record()];
    return !record.symbol && !record.instantiated_from &&
           !record.specialization;
}

bool Declaration::is_plain_function() const
{
    if (kind() != DeclarationKind::Function)
        return false;
    const Storage::FunctionRecord &record =
        home->functions[home->declarations[slot].detail.function_record()];
    return !record.instantiated_from && !record.specialization &&
           (!record.rare || !home->rare_functions[*record.rare].symbol);
}

Optional<Name> Declaration::unavailable_message() const
{
    Optional<Name> message = symbol_attributes().unavailable_message;
    auto from = instantiated_from();
    if (!message && from)
        message = from->symbol_attributes().unavailable_message;
    return message;
}

/* `advice`, of what is made from `of`, with that of `of` itself */
static void add_own_advice(UseAdvice &advice, Declaration of)
{
    auto kept = of.kept_attributes();
    if (!kept)
        return;
    const UseAdvice nearer = advice;
    advice = kept->advice;
    advice.merge(nearer);
}

UseAdvice Declaration::use_advice() const
{
    UseAdvice advice;
    Optional<Declaration> from = *this;
    while (from) {
        add_own_advice(advice, *from);
        /* ([impl.clang]: an explicit specialization of a class or variable
           template has its own alone) */
        Optional<Specialization> made;
        if (auto c = from->as_class()) {
            if (c->explicitly() == Explicitly::Specialized)
                return advice;
            made = c->specialization();
        } else if (auto f = from->as_function()) {
            made = f->specialization();
        } else if (auto v = from->as_variable()) {
            if (v->explicitly() == Explicitly::Specialized)
                return advice;
            made = v->specialization();
        }
        Optional<Declaration> pattern;
        if (made) {
            /* (a template declared and not defined has its own) */
            add_own_advice(advice, made->of());
            pattern = made->of().pattern();
        }
        if (!pattern)
            pattern = from->instantiated_from();
        from = pattern;
    }
    return advice;
}

Optional<Name> Declaration::abi_tag() const
{
    if (auto own = symbol_attributes().abi_tag)
        return own;
    if (auto from = instantiated_from())
        return from->symbol_attributes().abi_tag;
    Optional<Specialization> made;
    if (auto c = as_class())
        made = c->specialization();
    else if (auto function = as_function())
        made = function->specialization();
    if (made)
        if (auto pattern = made->of().pattern())
            return pattern->symbol_attributes().abi_tag;
    return none_value;
}

bool Function::is_noreturn() const
{
    return record().noreturn_;
}

Optional<Expression> Function::explicit_condition() const
{
    if (auto condition = rare().explicit_condition)
        return Expression(*home, *condition);
    return none_value;
}

Optional<Expression> Function::trailing_requires_clause() const
{
    Function declared = *this;
    while (!declared.rare().trailing_requires_clause) {
        Optional<Function> from = declared.inherited_from();
        if (!from)
            if (auto member = declared.instantiated_from())
                from = member->as_function();
        if (!from)
            return none_value;
        declared = *from;
    }
    return Expression(*home, *declared.rare().trailing_requires_clause);
}

bool Function::is_inline_out_of_class() const
{
    return record().inline_out_of_class;
}

bool Function::is_declared_inline() const
{
    Function declared = *this;
    for (;;) {
        Optional<Declaration> from = declared.instantiated_from();
        if (auto made = declared.specialization(); made && !from)
            from = made->of().pattern();
        if (!from || !from->as_function())
            return declared.is_inline();
        declared = *from->as_function();
    }
}

bool Function::is_declared_outside() const
{
    return record().declared_outside;
}

bool Function::is_ineligible() const
{
    return record().ineligible;
}

bool Function::is_explicit() const
{
    return record().explicit_;
}

bool Function::is_inline() const
{
    return record().inline_;
}

bool Function::is_static_member() const
{
    return record().static_member;
}

bool Function::is_virtual() const
{
    return record().virtual_;
}

bool Function::is_pure() const
{
    return record().pure;
}

uint32_t Function::vtable_slot() const
{
    return rare().vtable_slot;
}

bool Function::is_final() const
{
    return record().final_;
}

bool Function::is_constructor() const
{
    return record().constructor;
}

Optional<Expression> Function::member_initializer(Declaration target) const
{
    const auto &stored = rare();
    if (stored.initialized.count == 0)
        return none_value;
    for (auto [variable, initializer] :
         std::views::zip(home->variable_lists.run(stored.initialized.first,
                                                  stored.initialized.count),
                         home->expression_lists.run(stored.initializers.first,
                                                    stored.initializers.count)))
        if (variable == target.index())
            return Expression(*home, initializer);
    return none_value;
}

Optional<Expression> Function::direct_base_initializer(Declaration target) const
{
    const auto &stored = rare();
    Optional<Expression> found;
    if (stored.initialized.count == 0)
        return found;
    for (auto [variable, initializer] :
         std::views::zip(home->variable_lists.run(stored.initialized.first,
                                                  stored.initialized.count),
                         home->expression_lists.run(stored.initializers.first,
                                                    stored.initializers.count)))
        if (variable == target.index())
            found = Expression(*home, initializer);
    return found;
}

Optional<Class> Function::class_of_instance() const
{
    if (auto befriending = friend_of_instance())
        return befriending;
    return member_of();
}

Optional<Class> Function::friend_of_instance() const
{
    auto found = rare().friend_of_instance;
    if (!found)
        return none_value;
    return Declaration(*home, *found).as_class();
}

bool Function::friend_constraint_enclosing() const
{
    return record().friend_names_enclosing;
}

Optional<Class> Function::object_class() const
{
    if (is_static_member() || has_explicit_object())
        return none_value;
    return member_of();
}

bool Function::has_explicit_object() const
{
    ParameterList list = parameters();
    return !list.empty() && (*list.begin()).explicit_object;
}

bool Function::is_called_on_object() const
{
    return member_of() && !is_static_member();
}

ConstexprKind Function::constexpr_kind() const
{
    return record().constexpr_kind;
}

bool Variable::is_constexpr() const
{
    return record().constexpr_;
}

bool Variable::is_thread_local() const
{
    return record().thread_ != ThreadStorage::None;
}

ThreadStorage Variable::thread_storage() const
{
    return record().thread_;
}

bool Variable::is_copied_array() const
{
    return record().copied_array;
}

bool Variable::is_constinit() const
{
    return record().constinit_;
}

bool Variable::is_inline() const
{
    return variable_record(*home, slot).inline_;
}

bool is_object_value(Type type)
{
    return type.as_class() || type.as_vector() || type.as_complex();
}

Optional<Specialization> Variable::parameter_object() const
{
    if (auto values = record().parameter_object)
        return Specialization(*home, *values);
    return none_value;
}

bool Variable::is_referenced() const
{
    return record().referenced;
}

bool Variable::keeps_temporaries() const
{
    return record().keeps_temporaries;
}

bool Variable::is_initializer_refused() const
{
    return record().initializer_refused;
}

bool Variable::is_directly_initialized() const
{
    return record().directly_initialized;
}

ConstantState Variable::constant_state() const
{
    ConstantState state = record().constant;
    if (state == ConstantState::Evaluating && hack_threaded) {
        /* HACK: a cycle to the thread that evaluates it alone; others wait */
        HackLock hack;
        std::atomic_signal_fence(std::memory_order_acquire);
        state = record().constant;
    }
    return state;
}

uint64_t Variable::constant_value() const
{
    return record().value;
}

Optional<Expression> Variable::binding() const
{
    return handle<Expression>(*home, record().binding);
}

Optional<Variable> Variable::held_binding() const
{
    if (binding())
        return none_value;
    auto after = Declaration(*this).scope().members_after(*this);
    if (after.begin() == after.end())
        return none_value;
    auto next = (*after.begin()).as_variable();
    if (!next || !next->binding())
        return none_value;
    Expression lvalue = *next->binding();
    if (lvalue.kind() != ExpressionKind::Name ||
        !(lvalue.named() == Declaration(*this)))
        return none_value;
    return next;
}

bool Variable::is_potentially_constant() const
{
    Type t = type();
    if (t.as_reference() || record().binding)
        return false;
    if (is_constexpr())
        return true;
    /* [expr.const]/3: "of const-qualified integral or enumeration type" */
    return t.is_const() && !t.is_volatile() &&
           (t.is_integral() || t.is_enumeration());
}

StorageDuration Variable::storage_duration() const
{
    return record().duration;
}

bool Declaration::has_c_language_linkage() const
{
    return home->declarations[slot].c_language;
}

bool Declaration::has_c_symbol() const
{
    return has_c_language_linkage() && !has_internal_linkage() &&
           name().is_identifier();
}

/* (the bit beside a MemberAccess's that marks it written) */
static constexpr uint8_t access_written_bit = 8;

MemberAccess Declaration::member_access() const
{
    uint8_t access = home->declarations[slot].access & 7;
    if (!access)
        return MemberAccess::Public;
    return static_cast<MemberAccess>(access);
}

bool Declaration::access_written() const
{
    return (home->declarations[slot].access & access_written_bit) != 0;
}

bool Declaration::has_internal_linkage() const
{
    if (declared_internal())
        return true;
    /* [basic.link]/4: "a name having namespace scope ... has its linkage
       determined as follows: if the enclosing namespace has internal
       linkage, the name has internal linkage" ([impl.clang]: but for a C
       language linkage's) */
    if (scope().in_unnamed_namespace() && !has_c_language_linkage())
        return true;
    /* [basic.link]/5: a class member's linkage is its class's */
    if (auto owner = scope().owner(); owner && owner->as_class())
        return owner->has_internal_linkage();
    /* [temp.pre]/7: "Specializations (explicit or implicit) of a template
       that has internal linkage are distinct from all specializations in
       other translation units" */
    Optional<Specialization> made;
    if (auto function = as_function())
        made = function->specialization();
    else if (auto variable = as_variable())
        made = variable->specialization();
    if (made)
        if (auto pattern = made->of().pattern())
            return pattern->declared_internal();
    return false;
}

bool Declaration::declared_internal() const
{
    return home->declarations[slot].internal;
}

bool Declaration::is_attached_to_module() const
{
    return home->declarations[slot].attached;
}

bool Declaration::is_exported() const
{
    return home->declarations[slot].exported;
}

bool Declaration::is_without_linkage() const
{
    return home->declarations[slot].without_linkage;
}

bool Declaration::has_module_linkage() const
{
    const Storage::DeclarationRecord &record = home->declarations[slot];
    return record.attached && !record.exported && !has_internal_linkage();
}

uint32_t Function::first_sized_parameter() const
{
    uint32_t position = 0;
    for (Parameter parameter : parameters()) {
        position++;
        if (parameter.object_size)
            return position;
    }
    return 0;
}

bool Function::is_coroutine() const
{
    return record().coroutine;
}

bool Function::is_deleted() const
{
    return record().deleted;
}

Optional<Function> Function::inherited_from() const
{
    auto from = rare().inherited_from;
    if (!from)
        return none_value;
    return Declaration(*home, *from).as_function();
}

Function Function::original_constructor() const
{
    Function original = *this;
    while (auto from = original.inherited_from())
        original = *from;
    return original;
}

bool Function::is_implicit() const
{
    return record().implicit_;
}

bool Function::is_trivial() const
{
    return record().trivial;
}

bool Function::is_ignored() const
{
    return record().ignored;
}

bool Function::is_refused() const
{
    return record().refused;
}

bool Function::copies_atomic_class() const
{
    return record().atomic_copy;
}

bool Function::is_defaulted() const
{
    return record().defaulted;
}

Optional<Name> Function::deleted_message() const
{
    return rare().deleted_message;
}

bool Function::is_virtual_written() const
{
    return record().virtual_written;
}

bool Function::is_override_written() const
{
    return record().override_written;
}

bool Function::is_comparison_reported() const
{
    return record().comparison_reported;
}

bool Function::is_ill_formed_comparison() const
{
    return record().ill_formed_comparison;
}

bool Function::has_diagnosed_body() const
{
    return record().diagnosed_body;
}

bool Function::has_failed_body() const
{
    return record().body_failed;
}

bool Function::is_failed_coroutine() const
{
    return record().failed_coroutine;
}

bool Function::is_defaulted_later() const
{
    return record().defaulted_later;
}

Optional<const BuiltinDescriptor &> Function::builtin_descriptor() const
{
    uint16_t row = rare().builtin;
    if (row == 0)
        return none_value;
    if (row > builtin_table.size() + x86_builtin_table.size())
        return wasm_builtin_table[row - 1 - builtin_table.size() -
                                  x86_builtin_table.size()];
    if (row > builtin_table.size())
        return x86_builtin_table[row - 1 - builtin_table.size()];
    return builtin_table[row - 1];
}

bool Function::is_replaceable_allocation() const
{
    return rare().replaceable_allocation != ReplaceableAllocation::None;
}

bool Function::is_implicitly_declared_allocation() const
{
    return rare().replaceable_allocation == ReplaceableAllocation::Implicit;
}

BuiltinId Function::library_builtin() const
{
    if (auto descriptor = builtin_descriptor()) {
        if (*descriptor->library)
            return descriptor->id;
        return BuiltinId::None;
    }
    if (body())
        return BuiltinId::None;
    return rare().library_builtin;
}

X86Operation Function::header_instruction() const
{
    if (body())
        return X86Operation::None;
    return rare().header_instruction;
}

BuiltinId Function::builtin() const
{
    if (auto descriptor = builtin_descriptor())
        return descriptor->id;
    return BuiltinId::None;
}

bool Function::is_main() const
{
    return record().main;
}

Location Variable::definition_where() const
{
    if (auto at = record().defined_at)
        return *at;
    return where();
}

Type Variable::type() const
{
    const Type type = Type::bound(*home, record().type);
    /* ([basic.types]/6: a declaration after this may complete it) */
    if (home->watch && type.is_array_of_unknown_bound()) [[unlikely]]
        Declaration(*this).tell_undefined_asked();
    return type;
}

Optional<Expression> Variable::initializer() const
{
    if (home->watch && !record().initializer) [[unlikely]]
        Declaration(*this).tell_undefined_asked();
    return handle<Expression>(*home, record().initializer);
}

ConstantValue Expression::value() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    switch (record.kind) {
    case ExpressionKind::TypeTrait:
        return ConstantValue::of(record.payload.type_trait.value);
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
        return ConstantValue::of(record.payload.noexcept_.value);
    case ExpressionKind::Enumerator:
        return Declaration(*home, record.payload.name.declaration)
            .as_enumerator()
            ->value();
    case ExpressionKind::SizeOf:
        return ConstantValue::of(uint64_t{record.payload.measured.high} << 32 |
                                 record.payload.measured.low);
    case ExpressionKind::OffsetOf:
        return ConstantValue::of(uint64_t{record.payload.evaluated.high} << 32 |
                                 record.payload.evaluated.low);
    default:
        break;
    }
    Storage::ExpressionRecord::Literal literal =
        record.of(ExpressionKind::Literal).literal;
    return home->constant_of(record.type,
                             uint64_t{literal.high} << 32 | literal.low);
}

ConstantValue Expression::constant() const
{
    const Storage::ExpressionRecord &record = home->expressions[slot];
    Storage::ExpressionRecord::Evaluated kept =
        record.of(ExpressionKind::Constant).evaluated;
    uint64_t bits = uint64_t{kept.high} << 32 | kept.low;
    /* (a glvalue's is its address) */
    if (record.category != ValueCategory::Prvalue)
        return ConstantValue::of(bits);
    return home->constant_of(record.type, bits);
}

Expression Expression::object() const
{
    return {*home,
            home->expressions[slot].of(ExpressionKind::Member).member.object};
}

DataMember Expression::accessed_member() const
{
    return {*home,
            home->expressions[slot].of(ExpressionKind::Member).member.member};
}

Expression Expression::designated_object() const
{
    /* member accesses, their base conversions and subscripts, as
       ExpressionRules::offset_of walks them and as they are before
       instantiation */
    Expression e = *this;
    while (true) {
        if (e.kind() == ExpressionKind::Member)
            e = e.object();
        else if (e.kind() == ExpressionKind::Conversion)
            e = e.operand();
        else if (e.kind() == ExpressionKind::Indirection &&
                 e.operand().kind() == ExpressionKind::Binary &&
                 e.operand().left().kind() == ExpressionKind::Conversion)
            e = e.operand().left().operand();
        else if (e.kind() == ExpressionKind::Dependent ||
                 e.kind() == ExpressionKind::DependentMember)
            /* (a dependent subscript's array, or a member of a dependent
               base's object) */
            e = e.operand(0);
        else
            return e;
    }
}

bool Expression::through_arrow() const
{
    const Storage::ExpressionRecord &e = home->expressions[slot];
    if (e.kind == ExpressionKind::MemberPointerAccess)
        return e.payload.sequenced.arrow;
    return e.of(ExpressionKind::Member).member.arrow;
}

bool Expression::spelled_vendor_alignof() const
{
    return home->expressions[slot].of(ExpressionKind::SizeOf).measured.vendor;
}

bool Expression::measures_alignment() const
{
    return home->expressions[slot].of(ExpressionKind::SizeOf).measured.alignof_;
}

bool Expression::counts_pack() const
{
    return home->expressions[slot].of(ExpressionKind::SizeOf).measured.pack;
}

bool Expression::counted_pack() const
{
    return home->expressions[slot].of(ExpressionKind::SizeOf).measured.counted;
}

Optional<SpecializationIndex> Expression::captured_pack() const
{
    const Storage::ExpressionRecord::Measured &measured =
        home->expressions[slot].of(ExpressionKind::SizeOf).measured;
    if (!measured.captured)
        return none_value;
    return measured.of.elements;
}

Optional<Expression> Expression::measured_operand() const
{
    const Storage::ExpressionRecord::Measured &measured =
        home->expressions[slot].of(ExpressionKind::SizeOf).measured;
    if (!measured.of_expression)
        return none_value;
    return Expression(*home, measured.of.operand);
}

Statement Expression::body() const
{
    return {*home, home->expressions[slot]
                       .of(ExpressionKind::StatementExpression)
                       .block.body};
}

Label Expression::label() const
{
    return {*home,
            home->expressions[slot].of(ExpressionKind::LabelAddress).label};
}

Type Expression::measured_type() const
{
    const Storage::ExpressionRecord::Measured &measured =
        home->expressions[slot].of(kind()).measured;
    if (measured.of_expression)
        return Expression(*home, measured.of.operand).type();
    return Type::bound(*home, measured.of.type);
}

LiteralCategory Expression::literal_category() const
{
    return home->expressions[slot].of(ExpressionKind::Literal).literal.category;
}

StringUnits Expression::string_units() const
{
    return home->expressions[slot].of(ExpressionKind::StringLiteral).string;
}

bool Expression::is_null_pointer_constant() const
{
    if (!is_prvalue())
        return false;
    if (type().fundamental_type() == FundamentalType::StdNullptrT)
        return true;
    return kind() == ExpressionKind::Literal &&
           literal_category() == LiteralCategory::Integer &&
           value() == ConstantValue{};
}

uint32_t Expression::parentheses() const
{
    return home->expressions[slot].parentheses;
}

TypeTraitKind Expression::trait() const
{
    const auto &v = home->expressions[slot].of(ExpressionKind::TypeTrait);
    return home->type_traits[v.type_trait.record].trait;
}

uint32_t Expression::trait_arity() const
{
    const auto &v = home->expressions[slot].of(ExpressionKind::TypeTrait);
    return home->type_traits[v.type_trait.record].arguments.count;
}

Type Expression::trait_argument(uint32_t i) const
{
    const auto &v = home->expressions[slot].of(ExpressionKind::TypeTrait);
    Run<StoredType> run = home->type_traits[v.type_trait.record].arguments;
    return Type::bound(*home, home->listed_types[run.first.after(i)]);
}

Optional<Expression> Expression::trait_operand() const
{
    const auto &v = home->expressions[slot].of(ExpressionKind::TypeTrait);
    if (auto operand = home->type_traits[v.type_trait.record].operand)
        return Expression(*home, *operand);
    return none_value;
}

bool Scope::is_global() const
{
    return !home->scopes[slot].enclosing;
}

bool Namespace::is_std() const
{
    return home->namespaces[home->declarations[slot].detail.namespace_record()]
        .std_;
}

bool Scope::in_unnamed_namespace() const
{
    return home->scopes[slot].unnamed;
}

Optional<Declaration> Scope::class_or_enumeration(Name name) const
{
    if (auto found = find(name))
        if (found->as_class() || found->as_enumeration())
            return found;
    if (auto hidden = hidden_type(name))
        return Declaration(*home, through_using(*home, hidden->index()));
    return none_value;
}

Optional<Declaration> Scope::hidden_type(Name name) const
{
    for (Optional<DeclarationIndex> d = home->scopes[slot].hidden_types; d;
         d = home->declarations[*d].same_name)
        if (home->declarations[*d].name == name &&
            (!home->module_units.filters ||
             home->seen_from(home->module_units.current(), *d)))
            return Declaration(*home, *d);
    return none_value;
}

bool LookupEntry::is_block_declaration() const
{
    return home->declarations[at].block_declaration;
}

Scope Scope::outside_template_parameters() const
{
    Scope scope = *this;
    while (scope.is_template_parameters())
        scope = *scope.enclosing();
    return scope;
}

Scope Scope::namespace_or_block() const
{
    Scope at = *this;
    while (at.kind() != ScopeKind::Namespace && at.kind() != ScopeKind::Block)
        at = *at.enclosing();
    return at;
}

bool Scope::is_templated() const
{
    if (!home->scopes[slot].in_template_parameters)
        return false;
    for (Optional<Scope> region = *this; region; region = region->enclosing()) {
        /* (each test is of one kind of scope: most are of neither) */
        ScopeKind kind = region->kind();
        if (kind == ScopeKind::TemplateParameters)
            return true;
        if (kind == ScopeKind::FunctionParameters && instantiated_body(*region))
            return false;
        if (kind == ScopeKind::Class && known_closure(*region))
            return false;
    }
    return false;
}

bool Scope::is_block() const
{
    return kind() == ScopeKind::Block ||
           kind() == ScopeKind::FunctionParameters;
}

Optional<Function> Scope::function() const
{
    Optional<Scope> at = *this;
    while (at && at->kind() == ScopeKind::Block)
        at = at->enclosing();
    if (!at || at->kind() != ScopeKind::FunctionParameters)
        return none_value;
    auto of = home->scopes[at->index()].function;
    if (!of)
        return none_value;
    return Declaration(*home, *of).as_function();
}

ScopeEntry Scope::entry() const
{
    return home->scopes[slot].entry;
}

bool Scope::encloses(Scope inner) const
{
    for (Optional<Scope> around = inner; around; around = around->enclosing())
        if (*around == *this)
            return true;
    return false;
}

Scope::Members Scope::end() const
{
    return {home, none_value};
}

Optional<Scope> LookupResult::scope() const
{
    if (!found)
        return none_value;
    return found->scope();
}

LookupEntry LookupResult::Iterator::entry() const
{
    return LookupEntry(Declaration(*home, *at));
}

LookupResult::Iterator &LookupResult::Iterator::operator++()
{
    /* (listed: each namespace's own, in declaration order) */
    if (listed) {
        at = none_value;
        while (!at && rest.count) {
            DeclarationIndex next = home->found_together[rest.first];
            rest.first = rest.first.after(1);
            rest.count--;
            if (!bound || next.precedes(*bound))
                at = next;
        }
        return *this;
    }
    at = visible(*home, home->declarations[*at].same_name);
    /* (a name's declarations are chained in declaration order) */
    if (at && bound && !(*at).precedes(*bound))
        at = none_value;
    return *this;
}

LookupResult LookupResult::injected_class_name(Class c)
{
    LookupResult itself{Optional<Declaration>(c)};
    itself.injected = true;
    /* (none after it in its scope's chain) */
    itself.bound = c.index();
    return itself;
}

LookupResult LookupResult::conversion_function(Declaration f)
{
    LookupResult itself{Optional<Declaration>(f)};
    /* (the others of the shared name are of other types) */
    itself.bound = f.index();
    return itself;
}

void LookupResult::named_in(Class c)
{
    naming_ = c;
}

bool LookupResult::all_functions() const
{
    bool all = true;
    for (Declaration d : *this)
        all = all && (d.as_function() || d.as_template());
    return all;
}

bool LookupResult::has_function_template() const
{
    bool has = false;
    for (Declaration d : *this)
        if (auto t = d.as_template())
            has = has || t->templated() == DeclarationKind::Function;
    return has;
}

Optional<Function> LookupResult::only_function() const
{
    Optional<Function> only;
    for (Declaration d : *this) {
        auto function = d.as_function();
        if (!function || function->object_class() || function->is_templated() ||
            (only && *only != *function))
            return none_value;
        only = function;
    }
    return only;
}

bool LookupResult::has_non_static_member_function() const
{
    for (Declaration d : *this) {
        Optional<Function> f = d.as_function();
        /* [temp.mem]/1: a member function template, by its pattern */
        if (auto t = d.as_template())
            if (auto pattern = t->pattern())
                f = pattern->as_function();
        if (f && f->is_called_on_object())
            return true;
    }
    return false;
}

LookupResult LookupResult::declared_before(DeclarationIndex limit) const
{
    /* (of several namespaces: the first declared before it, and the
       others) */
    if (several) {
        Iterator earlier = begin();
        earlier.bound = limit;
        if (!(*earlier.at).precedes(limit))
            ++earlier;
        if (!earlier.at)
            return {};
        LookupResult made(earlier.entry().introduction(), earlier.rest);
        made.bound = limit;
        return made;
    }
    if (!found || !found->index().precedes(limit))
        return {};
    LookupResult made(found);
    made.bound = limit;
    return made;
}

Scope::MembersAfter Scope::members_after(Optional<Declaration> last) const
{
    if (!last)
        return {begin()};
    /* a tail of this scope's list: another's would walk the wrong chain */
    VCHECK(last->scope() == *this);
    return {Members(home, home->declarations[last->index()].next)};
}

Optional<Declaration> Scope::last() const
{
    return handle<Declaration>(*home, home->scopes[slot].last);
}

Declaration Scope::Members::operator*() const
{
    return {*home, *at};
}

bool Namespace::is_inline() const
{
    return home->namespaces[home->declarations[slot].detail.namespace_record()]
        .inline_;
}

Optional<uint32_t> Template::first_pack() const
{
    uint32_t i = 0;
    for (TemplateParameter p : parameters()) {
        if (p.pack)
            return i;
        i++;
    }
    return none_value;
}

ClassKey Template::declared_key() const
{
    Template first = origin();
    if (auto declared = first.pattern())
        if (auto c = declared->as_class())
            return c->key();
    return template_record(*home, first.slot).key;
}

bool Template::is_concept() const
{
    return template_record(*home, slot).concept_;
}

Optional<Expression> Template::constraint() const
{
    return handle<Expression>(*home, template_record(*home, slot).constraint);
}

Optional<Expression> Template::requires_clause() const
{
    return handle<Expression>(*home,
                              template_record(*home, slot).requires_clause);
}

Optional<Expression> Template::trailing_requires_clause() const
{
    return handle<Expression>(
        *home, template_record(*home, slot).trailing_requires_clause);
}

Declaration Specialization::declaration() const
{
    return {*home, home->specializations[slot].made};
}

uint16_t Template::depth_without_parameters() const
{
    const Storage::TemplateRecord &t = template_record(*home, slot);
    if (!t.partial)
        return 0;
    return Specialization(
               *home,
               *Type::bound(*home, t.partial_of).as_dependent_specialization())
        .of()
        .depth();
}

uint32_t Specialization::written_argument_count() const
{
    return argument_count() - home->specializations[slot].default_arguments;
}

Optional<uint16_t> Specialization::left_out() const
{
    return home->specializations[slot].left_out;
}

Type Specialization::argument_type(uint32_t i) const
{
    return Type::bound(*home, argument(i).type);
}

ConstantValue Specialization::argument_value(uint32_t i) const
{
    TemplateArgument given = argument(i);
    return home->constant_of(given.type, given.kept());
}

Optional<FriendIndex> Class::first_friend() const
{
    return record().friends;
}

uint32_t Class::required_alignment() const
{
    return uint32_t{1} << record().required_alignment;
}

bool Class::ends_with_empty() const
{
    return record().ends_with_empty;
}

bool Class::leads_with_empty() const
{
    return record().leads_with_empty;
}

bool Class::has_leading_table_pointer() const
{
    return record().leading_table_pointer;
}

uint32_t Class::base_table_pointer() const
{
    check_element(has_virtual_bases());
    return home->bases[record().first_virtual_base].base_table_pointer;
}

Optional<UnnamedBitFieldIndex> Class::first_unnamed_bit_field() const
{
    auto last = record().last_unnamed_bit_field;
    if (!last)
        return none_value;
    return home->unnamed_bit_fields[*last].next;
}

UnnamedBitField
Class::next_unnamed_bit_field(Optional<UnnamedBitFieldIndex> &cursor) const
{
    const UnnamedBitFieldRecord &field = home->unnamed_bit_fields[*cursor];
    if (*cursor == *record().last_unnamed_bit_field)
        cursor = none_value;
    else
        cursor = field.next;
    return {.type = Type::bound(*home, field.type),
            .before = field.before,
            .alignment = field.alignment,
            .width = field.width,
            .packed = field.packed,
            .dependent_width = field.dependent_width,
            .bit_offset = field.bit_offset};
}

bool Class::has_unnamed_bits() const
{
    bool found = false;
    for (auto at = first_unnamed_bit_field(); at;)
        found = next_unnamed_bit_field(at).width != 0 || found;
    return found;
}

/* [temp.friend]/1: whether `d` is what the friend `t` stands for: the
   template itself or its pattern (a class template's is known once its
   body is analysed: by its name till then) */
static bool befriended_template(Template t, Declaration d)
{
    if (t.pattern() && *t.pattern() == d)
        return true;
    if (t.templated() == DeclarationKind::Function || !(d.name() == t.name()))
        return false;
    /* (a pattern is in its parameters' region, and a template's only once
       its body is analysed) */
    auto other = d.as_template();
    Scope scope = d.scope();
    if (!other) {
        if (!scope.is_template_parameters())
            return false;
        scope = *scope.enclosing();
    }
    if (!(scope == t.scope()))
        return false;
    if (other)
        return other->templated() == t.templated() &&
               other->parameter_count() == t.parameter_count();
    return (t.templated() == DeclarationKind::Class) ==
           static_cast<bool>(d.as_class());
}

bool Class::is_friend(Declaration d) const
{
    for (Optional<FriendIndex> f = first_friend(); f;
         f = home->friends[*f].next) {
        DeclarationIndex friend_ = home->friends[*f].friend_;
        if (friend_ == d.index())
            return true;
        auto t = Declaration(*home, friend_).as_template();
        if (t && befriended_template(*t, d))
            return true;
    }
    return false;
}

bool Class::befriends_specialization_of(Class c) const
{
    bool found = false;
    for (Optional<FriendIndex> f = first_friend(); f;
         f = home->friends[*f].next) {
        auto friend_ = Declaration(*home, home->friends[*f].friend_).as_class();
        if (!friend_ || !friend_->specialization())
            continue;
        /* (the template's pattern may be the class being defined, not its
           pattern yet) */
        Template of = friend_->specialization()->of();
        auto around = c.scope().enclosing();
        found = found || (c.scope().is_template_parameters() &&
                          of.name() == c.name() && of.scope() == *around);
    }
    return found;
}

Optional<Declaration> Class::next_friend(Optional<FriendIndex> &cursor) const
{
    if (!cursor)
        return none_value;
    const FriendRecord &record = home->friends[*cursor];
    Declaration befriended(*home, record.friend_);
    cursor = record.next;
    return befriended;
}

bool Declaration::is_hidden() const
{
    return home->declarations[index()].hidden;
}

Optional<Class> Class::instantiation_pattern() const
{
    Optional<DeclarationIndex> pattern = record().instantiation_pattern;
    if (!pattern)
        return none_value;
    return Declaration(*home, *pattern).as_class();
}

Specialization Class::instantiation_arguments() const
{
    if (auto deduced = record().instantiation_arguments)
        return {*home, *deduced};
    return *specialization();
}

Optional<Specialization> Class::specialization() const
{
    auto s = record().specialization;
    if (!s)
        return none_value;
    return Specialization(*home, *s);
}

Optional<Template> Class::class_template() const
{
    auto declared = record().templated_by;
    if (!declared)
        return none_value;
    Template of = *Declaration(*home, *declared).as_template();
    if (auto partial = of.partial_of())
        return Specialization(*home, *partial->as_dependent_specialization())
            .of();
    return of;
}

Storage::HiddenKey Storage::hidden_key(Name name) const
{
    return {.number = name.packed()};
}

/* (what two functions' parameters are compared by, ParameterList's ==,
   gives one key; the walk of the key compares the rest) */
Storage::HiddenKey Storage::hidden_key(Name name, ParameterList types) const
{
    uint32_t number = name.packed();
    for (Parameter parameter : types)
        number = common::hash_u64(common::pair_key(
            number, parameter.type.unqualified().stored().hashed()));
    return {.number = number};
}

Storage::HiddenKey Storage::hidden_key(Declaration hidden) const
{
    if (auto function = hidden.as_function())
        return hidden_key(hidden.name(), function->parameters());
    return hidden_key(hidden.name());
}

Optional<Class> Scope::hidden_class(Name name) const
{
    for (Optional<DeclarationIndex> d =
             home->newest_hidden(slot, home->hidden_key(name));
         d; d = home->declarations[*d].next) {
        Declaration declared(*home, *d);
        if (declared.name() == name)
            if (auto c = declared.as_class())
                return c;
    }
    return none_value;
}

bool Variable::is_completed_array() const
{
    return record().completed_array;
}

bool Variable::is_defined_outside() const
{
    return record().defined_outside;
}

bool Variable::is_initialized_outside() const
{
    return record().initialized_outside;
}

Instantiation Variable::instantiation() const
{
    Instantiation state = record().instantiation;
    if (hack_sema && state == Instantiation::Defining && hack_wait(hack_key(HackKind::Variable, slot.hashed())))
        state = std::atomic_ref(const_cast<Instantiation &>(record().instantiation)).load(std::memory_order_acquire);
    return state;
}

Explicitly Variable::explicitly() const
{
    return record().explicitly;
}

Optional<Specialization> Variable::specialization() const
{
    auto s = home->variables[home->declarations[slot].detail.variable_record()]
                 .specialization;
    if (!s)
        return none_value;
    return Specialization(*home, *s);
}

Instantiation Function::instantiation() const
{
    return home->functions[home->declarations[slot].detail.function_record()]
        .instantiation;
}

Explicitly Function::explicitly() const
{
    return home->functions[home->declarations[slot].detail.function_record()]
        .explicitly;
}

void Class::hack_settle() const
{
    const ClassRecordIndex c = home->declarations[index()].detail.class_record();
    const Instantiation state = home->classes[c].instantiation;
    if (state != Instantiation::NotBegun && state != Instantiation::Used && state != Instantiation::Defining)
        std::atomic_ref(hack_settled[c.hashed() - 1]).store(1, std::memory_order_release);
}

bool Class::hack_whole() const
{
    return hack_settled[home->declarations[index()].detail.class_record().hashed() - 1];
}

Instantiation Class::instantiation() const
{
    Instantiation state = record().instantiation;
    if (hack_sema && state == Instantiation::Defining && hack_wait(hack_key(HackKind::Class, slot.hashed())))
        state = std::atomic_ref(const_cast<Instantiation &>(record().instantiation)).load(std::memory_order_acquire);
    return state;
}

Explicitly Class::explicitly() const
{
    return record().explicitly;
}

FunctionParameters Function::declared_parameters() const
{
    return home->functions[home->declarations[slot].detail.function_record()]
        .parameters;
}

bool Function::initializes_member_of(Class c) const
{
    bool found = false;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        found = found || member_initializer(d);
        if (auto inner = member->anonymous_class())
            found = found || initializes_member_of(*inner);
    }
    return found;
}

uint32_t Function::initializer_count() const
{
    return rare().initialized.count;
}

MemberInitializer Function::initializer(uint32_t i) const
{
    const Storage::RareFunctionRecord &record = rare();
    check_element(i < record.initialized.count &&
                  i < record.initializers.count);
    return {
        .target = {*home,
                   home->variable_lists[record.initialized.first.after(i)]},
        .initializer = {
            *home, home->expression_lists[record.initializers.first.after(i)]}};
}

Optional<Declaration> Declaration::instantiated_from() const
{
    const DeclarationDetail &detail = home->declarations[slot].detail;
    Optional<DeclarationIndex> pattern;
    switch (kind()) {
    case DeclarationKind::Function:
        pattern = home->functions[detail.function_record()].instantiated_from;
        break;
    case DeclarationKind::DataMember:
    case DeclarationKind::Variable:
        pattern = home->variables[detail.variable_record()].instantiated_from;
        break;
    case DeclarationKind::Template:
        pattern = home->templates[detail.template_record()].instantiated_from;
        break;
    case DeclarationKind::Class:
        /* (a specialization is instantiated from its template) */
        if (!as_class()->specialization())
            pattern =
                home->classes[detail.class_record()].instantiation_pattern;
        break;
    case DeclarationKind::Enumeration:
        pattern =
            home->enumerations[detail.enumeration_record()].instantiated_from;
        break;
    case DeclarationKind::Enumerator:
        pattern =
            home->enumerators[detail.enumerator_record()].instantiated_from;
        break;
    default:
        break;
    }
    if (!pattern)
        return none_value;
    return Declaration(*home, *pattern);
}

Optional<Declaration> Declaration::local_type() const
{
    Declaration at = *this;
    for (;;) {
        Scope in = at.scope();
        if (in.is_block())
            return at;
        auto owner = in.owner();
        if (!owner || !owner->as_class())
            return none_value;
        at = *owner;
    }
}

bool Declaration::is_pattern() const
{
    /* (a template's closure type is never defined, an instance's is, in the
       same scope) */
    if (auto c = as_class(); c && c->is_closure())
        return !c->is_defined();
    if (!home->scopes[scope().index()].in_template_parameters)
        return false;
    for (Optional<Scope> s = scope(); s; s = s->enclosing()) {
        ScopeKind kind = s->kind();
        if (kind == ScopeKind::TemplateParameters)
            return true;
        if (kind == ScopeKind::FunctionParameters && instantiated_body(*s))
            return false;
        /* (the body of an instantiation is in the template's scope) */
        auto owner = s->owner();
        if (!owner)
            continue;
        if (auto f = owner->as_function();
            f && (f->specialization() || f->instantiated_from()))
            return false;
    }
    return false;
}

Optional<Declaration> Expression::declaration() const
{
    auto shape = expression_shape(home->expressions[slot]);
    if (!shape.declaration)
        return none_value;
    return Declaration(*home, *shape.declaration);
}

uint32_t Expression::operand_count() const
{
    auto shape = expression_shape(home->expressions[slot]);
    uint32_t count = shape.field_count;
    if (shape.list)
        count += shape.list->count;
    return count;
}

Expression Expression::operand(uint32_t i) const
{
    auto shape = expression_shape(home->expressions[slot]);
    if (i < shape.field_count)
        return {*home, *shape.fields[i]};
    check_element(shape.list && i - shape.field_count < shape.list->count);
    return {
        *home,
        home->expression_lists[shape.list->first.after(i - shape.field_count)]};
}

Optional<Declaration> Template::guide_of() const
{
    return handle<Declaration>(*home, template_record(*home, slot).guide_of);
}

Optional<Template> Template::next_partial() const
{
    return handle<Template>(*home, template_record(*home, slot).next_partial);
}

Optional<Type> Template::partial_of() const
{
    const Storage::TemplateRecord &t = template_record(*home, slot);
    if (!t.partial)
        return none_value;
    return Type::bound(*home, t.partial_of);
}

uint32_t Template::obligation_count() const
{
    return template_record(*home, slot).obligation_count;
}

/* the i-th obligation of the template of record `t` */
static const Storage::Obligation &
obligation_of(const Storage &storage, const Storage::TemplateRecord &t,
              uint32_t i)
{
    check_element(i < t.obligation_count);
    return storage.obligations[t.first_obligation.after(i)];
}

Type Template::obligation(uint32_t i) const
{
    return Type::bound(
        *home, obligation_of(*home, template_record(*home, slot), i).type);
}

Optional<uint32_t> Template::obligation_default(uint32_t i) const
{
    return obligation_of(*home, template_record(*home, slot), i).default_of;
}

Optional<Property> Declaration::as_property() const
{
    if (kind() != DeclarationKind::Property)
        return none_value;
    return Property(*home, slot);
}

const auto &Property::record() const
{
    return home->properties[home->declarations[slot].detail.property_record()];
}

Type Property::type() const
{
    return Type::bound(*home, record().type);
}

Optional<Name> Property::getter() const
{
    return record().get;
}

Optional<Name> Property::setter() const
{
    return record().put;
}

bool Class::has_failed_member() const
{
    return record().member_failed;
}

bool Class::has_conversion_function() const
{
    for (Declaration member : members())
        if (member.name().is_conversion())
            return true;
    return false;
}

bool Class::has_lost_members() const
{
    return record().lost_members;
}

bool Class::may_lack_members() const
{
    if (has_lost_members())
        return true;
    for (BaseClass base : bases())
        if (base.base.may_lack_members())
            return true;
    return false;
}

ClassKey Class::key() const
{
    return record().key;
}

uint8_t Class::data_member_access() const
{
    return record().data_member_access;
}

bool Class::is_standard_layout() const
{
    return record().standard_layout;
}

BaseClass BaseList::Iterator::operator*() const
{
    const BaseRecord &stored = home->bases[at];
    return {.base = Class(*home, stored.base),
            .where = stored.where,
            .access = stored.access,
            .virtual_ = stored.virtual_,
            .offset = stored.offset,
            .construction_displacement = stored.construction_displacement,
            .record = at};
}

uint32_t Class::dependent_base_count() const
{
    return record().dependent_base_count;
}

Class::DependentBase Class::dependent_base(uint32_t i) const
{
    const Storage::ClassRecord &c = record();
    check_element(i < c.dependent_base_count);
    const DependentBaseRecord &d =
        home->dependent_bases[c.first_dependent_base.after(i)];
    return {.type = Type::bound(*home, d.type),
            .where = d.where,
            .access = d.access,
            .virtual_ = d.virtual_,
            .position = d.position};
}

BaseList Class::bases() const
{
    const Storage::ClassRecord &c = record();
    /* (one that is not complete has none either) */
    if (home->watch && c.base_count) [[unlikely]]
        tell_defined_asked();
    if (home->watch && !c.base_count) [[unlikely]]
        if (const auto &declared =
                home->declarations[Declaration(*this).index()];
            !declared.defined)
            Declaration(*this).tell_undefined_asked();
    if (home->found_undefined && !c.base_count) [[unlikely]]
        (void)is_defined();
    return {*home, c.first_base, c.base_count};
}

BaseList Class::virtual_bases() const
{
    const Storage::ClassRecord &c = record();
    if (home->watch && c.virtual_base_count) [[unlikely]]
        tell_defined_asked();
    return {*home, c.first_virtual_base, c.virtual_base_count};
}

Optional<BaseClass> Class::virtual_base(Class base) const
{
    for (BaseClass each : virtual_bases())
        if (Declaration(each.base) == Declaration(base))
            return each;
    return none_value;
}

/* [class.base.init]/13.1: "virtual base classes are initialized in the
   order they appear on a depth-first left-to-right traversal of the
   directed acyclic graph of base classes", each after its own bases */
static void construction_order(Class c, OwnedArray<Class> &out,
                               IndexSet<DeclarationIndex> &walked,
                               IndexSet<DeclarationIndex> &ordered)
{
    for (BaseClass base : c.bases()) {
        if (base.base.has_virtual_bases() && walked.insert(base.base.index()))
            construction_order(base.base, out, walked, ordered);
        if (base.virtual_ && ordered.insert(base.base.index()))
            out.append(base.base);
    }
}

void construction_order(Class c, OwnedArray<Class> &out)
{
    IndexSet<DeclarationIndex> walked;
    IndexSet<DeclarationIndex> ordered;
    construction_order(c, out, walked, ordered);
}

/* the subobjects of class `base` in `c`'s non-virtual part */
static Class::BaseSubobjects nonvirtual_subobjects(Class c, Class base)
{
    Class::BaseSubobjects found;
    for (BaseClass direct : c.bases()) {
        if (direct.virtual_)
            continue;
        Class::BaseSubobjects inner{.count = 1, .first_offset = 0};
        if (Declaration(direct.base) != Declaration(base))
            inner = nonvirtual_subobjects(direct.base, base);
        if (inner.count && !found.count)
            found.first_offset = direct.offset + inner.first_offset;
        found.count += inner.count;
    }
    return found;
}

/* (that `base` is none is what a unit without the class's definition has:
   that depends on it only when it is one) */
Class::BaseSubobjects Class::find_base(Class base) const
{
    if (!home->watch) [[likely]]
        return base_subobjects(base);
    (*home->watch).aside(true);
    BaseSubobjects found = base_subobjects(base);
    (*home->watch).aside(false);
    if (found.count)
        return base_subobjects(base);
    return found;
}

/* (a virtual base's are one set, along however many paths) */
Class::BaseSubobjects Class::base_subobjects(Class base) const
{
    BaseSubobjects found = nonvirtual_subobjects(*this, base);
    for (BaseClass shared : virtual_bases()) {
        BaseSubobjects inner{.count = 1, .first_offset = 0};
        if (Declaration(shared.base) != Declaration(base))
            inner = nonvirtual_subobjects(shared.base, base);
        /* (of a base both direct and virtual, the virtual one: the direct
           one is named apart, ConversionKind::DerivedToDirectBase) */
        if (inner.count &&
            (!found.count || Declaration(shared.base) == Declaration(base))) {
            found.first_offset = inner.first_offset;
            found.virtual_base = shared.base.index();
        }
        found.count += inner.count;
    }
    return found;
}

uint64_t Class::data_size() const
{
    return record().data_size;
}

Optional<Declaration> Class::anonymous_object() const
{
    auto object = record().anonymous_object;
    if (!object)
        return none_value;
    return Declaration(*home, *object);
}

Class Class::enclosing_named() const
{
    Class c = *this;
    for (auto object = c.anonymous_object(); object && object->as_data_member();
         object = c.anonymous_object())
        c = *object->scope().owner()->as_class();
    return c;
}

uint64_t Class::offset_in_named() const
{
    uint64_t offset = 0;
    Class c = *this;
    for (auto object = c.anonymous_object(); object && object->as_data_member();
         object = c.anonymous_object()) {
        offset += object->as_data_member()->offset();
        c = *object->scope().owner()->as_class();
    }
    return offset;
}

uint32_t Class::union_objects() const
{
    return record().union_objects;
}

uint32_t Class::largest_empty() const
{
    return record().largest_empty;
}

bool Class::is_pod_for_layout() const
{
    return record().pod_for_layout;
}

bool Class::is_empty() const
{
    return record().empty;
}

bool Class::is_structural() const
{
    return record().structural;
}

bool Class::has_overlapping_members() const
{
    return record().overlapping_members;
}

bool Class::has_constructors() const
{
    return record().constructors != 0 || record().inherits_constructors;
}

bool Class::inherits_constructors() const
{
    return record().inherits_constructors;
}

Optional<Function> Class::default_constructor() const
{
    auto found = record().default_constructor;
    if (!found)
        return none_value;
    return Function(*home, *found);
}

Optional<Function> Class::selected_default_constructor() const
{
    return handle<Function>(
        *home, kept_in(home->selected_default_constructors, index()));
}

bool Class::default_construction_refused() const
{
    return record().default_construction_refused;
}

Optional<Expression> Class::default_construction() const
{
    auto found = record().default_construction;
    if (!found)
        return none_value;
    return Expression(*home, *found);
}

Optional<Expression>
Class::base_construction_in(Class base, Optional<Function> constructor) const
{
    DeclarationIndex in = index();
    if (constructor)
        in = constructor->index();
    auto bound = kept_in(home->bound_initializers, {base.index(), in});
    if (!bound)
        return none_value;
    return Expression(*home, *bound);
}

bool Class::default_constructor_is_implicit() const
{
    if (record().constructors == 0 || record().inherits_default_constructor)
        return true;
    if (record().several_default_constructors)
        return false;
    auto constructor = default_constructor();
    return constructor && constructor->is_defaulted();
}

/* [class.default.ctor]/1: a constructor template's specialization is a
   default constructor where "each parameter that is not a function
   parameter pack has a default argument (including the case of a
   constructor with no parameters)" */
bool Class::has_default_constructor_template() const
{
    bool found = false;
    for (Declaration d : members()) {
        auto t = d.as_template();
        if (found || !t || t->templated() != DeclarationKind::Function ||
            !t->pattern())
            continue;
        Function f = *t->pattern()->as_function();
        found = f.is_constructor() && f.parameters().needs_no_argument();
    }
    return found;
}

Optional<Function> Class::provided_destructor() const
{
    auto declared = destructor();
    if (declared && declared->is_defaulted())
        return none_value;
    return declared;
}

Optional<DestructorDeallocation> Class::deallocation() const
{
    const Storage::ClassRecord &c = record();
    if (!c.deallocation_chosen)
        return none_value;
    DestructorDeallocation chosen{.function = none_value,
                                  .parameters = c.deallocation_parameters};
    if (c.deallocation)
        chosen.function = Function(*home, *c.deallocation);
    return chosen;
}

bool Class::is_fundamental_type_info() const
{
    return record().fundamental_type_info;
}

bool Class::lacks_deallocation() const
{
    return record().deallocation_missing;
}

bool Class::has_several_default_constructors() const
{
    return record().several_default_constructors;
}

/* [dcl.init]/7: "A class type T is const-default-constructible if
   default-initialization of T would invoke a user-provided constructor of
   T (not inherited from a base class) or if" each direct non-variant
   non-static data member has a default member initializer or is of a
   const-default-constructible class type, and each direct base is
   const-default-constructible (/7.4).  /7.2: "if T is a union with at least
   one non-static data member, exactly one variant member has a default
   member initializer"; an anonymous one is a member of its class here, and
   asked itself (/7.3).  `asked`: the classes that are, each asked once (one
   that is not ends the walk) */
static bool const_default_constructible(Class c,
                                        IndexSet<DeclarationIndex> &asked)
{
    if (!c.default_constructor_is_implicit())
        return c.default_constructor() || c.has_default_constructor_template();
    if (!asked.insert(c.index()))
        return true;
    if (c.key() == ClassKey::Union) {
        bool members = false;
        for (Declaration d : c.members()) {
            auto member = d.as_data_member();
            if (member && member->has_default_initializer())
                return true;
            members = members || member;
        }
        return !members;
    }
    for (BaseClass base : c.bases())
        if (!const_default_constructible(base.base, asked))
            return false;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        /* ([impl.clang], CWG497: a mutable one may be written later) */
        if (!member || member->default_initializer() || member->is_mutable())
            continue;
        auto inner = member->element_type().as_class();
        if (!inner || !const_default_constructible(*inner, asked))
            return false;
    }
    return true;
}

bool Class::is_const_default_constructible() const
{
    IndexSet<DeclarationIndex> asked;
    return const_default_constructible(*this, asked);
}

bool Class::declares_copy_constructor() const
{
    return record().copy_constructor_declared;
}

bool Class::is_closure() const
{
    return static_cast<bool>(record().closure);
}

Optional<Closure> Class::closure() const
{
    if (auto at = record().closure)
        return Closure(*home, *at);
    return none_value;
}

/* [dcl.init.aggr]/1.1, /1.4: "no user-declared or inherited
   constructors", no private or protected direct non-static data member,
   no virtual, private or protected direct base class */
bool Class::is_aggregate() const
{
    /* ([expr.prim.lambda.closure]/1: "The closure type is not an aggregate
       type") */
    bool aggregate =
        !is_closure() &&
        (!has_constructors() || record().aggregate_despite_constructors) &&
        !is_polymorphic() &&
        (data_member_access() & ~static_cast<uint8_t>(MemberAccess::Public)) ==
            0;
    for (BaseClass base : bases())
        aggregate =
            aggregate && base.access == MemberAccess::Public && !base.virtual_;
    /* ([impl.clang]: nor an indirect one) */
    return aggregate && !has_virtual_bases();
}

Optional<bool> Class::is_nontrivial_for_calls() const
{
    const auto &stored = record();
    switch (stored.calls) {
    case ClassCalls::Trivial:
        return false;
    case ClassCalls::Nontrivial:
        return true;
    case ClassCalls::Unknown:
        return none_value;
    case ClassCalls::Unsettled:
        break;
    }
    /* (no answer, which lowering refuses: one that asked for trivial_abi is
       not passed as its copies and destructor say) */
    if (Declaration(*this).symbol_attributes().trivial_abi)
        return none_value;
    return is_nontrivially_copied();
}

Optional<bool> Class::is_nontrivially_copied() const
{
    const auto &stored = record();
    if (stored.nontrivial_destructor)
        return true;
    if (stored.copies_declared)
        return stored.nontrivially_copied;
    if (stored.copy_constructor_declared || stored.nontrivial_copy ||
        stored.assignment_declared)
        return none_value;
    return false;
}

bool Class::declares_assignment() const
{
    return record().assignment_declared;
}

Optional<bool> Class::is_plain() const
{
    if (record().copies == ClassCopies::Unsettled)
        return none_value;
    return record().copies == ClassCopies::Plain;
}

bool Class::is_trivially_copyable() const
{
    return record().copies == ClassCopies::Plain ||
           record().copies == ClassCopies::Trivial;
}

Optional<bool> Class::is_default_constructible() const
{
    if (!record().default_constructible_known)
        return none_value;
    return record().default_constructible;
}

bool Class::has_restricted_destructor() const
{
    return record().restricted_destructor;
}

bool Class::has_undestroyable_subobject() const
{
    return record().undestroyable_subobject;
}

bool Class::copies_declared() const
{
    return record().copies_declared;
}

bool Class::has_nontrivial_assignment() const
{
    return record().nontrivial_assignment;
}

bool Class::has_nontrivial_copy() const
{
    return record().nontrivial_copy;
}

Optional<Function> Class::destructor() const
{
    return handle<Function>(*home, record().destructor);
}

bool Class::has_nontrivial_destructor() const
{
    return record().nontrivial_destructor;
}

bool Class::lacks_subobject() const
{
    return record().lacks_subobject;
}

bool Class::has_module_tables() const
{
    if (!is_defined() || !is_dynamic() || Declaration(*this).is_pattern())
        return false;
    Declaration outermost = *this;
    for (auto owner = outermost.scope().owner(); owner && owner->as_class();
         owner = outermost.scope().owner())
        outermost = *owner;
    Explicitly how = Explicitly::No;
    return outermost.is_attached_to_module() && !is_instantiated(how);
}

bool Class::is_instantiated(Explicitly &how) const
{
    how = Explicitly::No;
    for (Optional<Declaration> d = *this; d;) {
        auto of = d->as_class();
        /* (a member class may be specialized, of a class that is not) */
        if (of && of->explicitly() == Explicitly::Specialized)
            return false;
        if (of && how == Explicitly::No)
            how = of->explicitly();
        if (of && of->specialization())
            return true;
        Optional<Scope> around = d->scope();
        d = around->owner();
    }
    return false;
}

Optional<Function> Class::key_function(bool later_counts) const
{
    Explicitly how = Explicitly::No;
    if (!is_polymorphic() || is_instantiated(how))
        return none_value;
    for (Declaration d : members()) {
        auto f = d.as_function();
        if (!f || !f->is_virtual() || f->is_pure() ||
            f->constexpr_kind() != ConstexprKind::None)
            continue;
        if (!f->is_inline() || (f->is_inline_out_of_class() && !later_counts))
            return f;
    }
    return none_value;
}

bool Class::is_destroyed_elsewhere() const
{
    auto provided = provided_destructor();
    if (!provided || provided->is_defaulted() || provided->body())
        return false;
    /* (an instantiation's is defined here where its template's is) */
    auto pattern = provided->instantiated_from();
    return !pattern || !pattern->is_defined();
}

bool Class::is_constructed_elsewhere() const
{
    if (!has_constructors() || !default_constructor_is_implicit())
        return has_constructors();
    /* (one written `= default` makes its subobjects where it is used) */
    bool written = false;
    for (Declaration d : members())
        if (auto f = d.as_function(); f && f->is_constructor())
            written |= !f->is_defaulted() && !f->is_deleted();
    return written;
}

bool Class::is_marked_constructed() const
{
    return record().constructed || record().destroyed;
}

bool Class::has_constexpr_destructor() const
{
    return !record().nonconstexpr_destructor;
}

bool Class::has_constexpr_default_constructor() const
{
    return !record().nonconstexpr_default_constructor;
}

bool Class::has_nothrow_destruction() const
{
    return record().nothrow_destruction;
}

bool Class::is_literal() const
{
    return !record().nonliteral;
}

bool Class::is_abstract() const
{
    return record().abstract;
}

Optional<uint32_t> Class::virtual_destructor_slot() const
{
    return record().destructor_slot;
}

bool Class::has_flexible_array_member() const
{
    return record().flexible_array;
}

bool Class::is_final() const
{
    return record().final_;
}

bool Class::is_polymorphic() const
{
    return record().polymorphic;
}

uint32_t Class::vtable_functions() const
{
    return record().vtable_functions;
}

Optional<Class> Class::primary_base() const
{
    return handle<Class>(*home, record().primary_base);
}

bool Class::primary_base_is_virtual() const
{
    return record().primary_virtual;
}

uint64_t Class::nonvirtual_size() const
{
    return record().nonvirtual_size;
}

uint32_t Class::natural_alignment() const
{
    return uint32_t{1} << record().natural_alignment;
}

uint32_t Class::nonvirtual_alignment() const
{
    return record().nonvirtual_alignment;
}

bool Class::initializers_name_place() const
{
    return record().initializers_name_place;
}

bool Class::has_default_member_initializer() const
{
    return record().member_initialized;
}

bool Class::has_trivial_default_constructor() const
{
    return !record().nontrivial_default_constructor;
}

bool Class::has_trivial_default() const
{
    return has_trivial_default_constructor() &&
           (default_constructor() || default_constructor_is_implicit());
}

uint64_t Class::size() const
{
    return record().size;
}

uint32_t Class::alignment() const
{
    return record().alignment;
}

uint64_t DataMember::offset() const
{
    return record().value;
}

bool DataMember::is_mutable() const
{
    return record().mutable_;
}

uint32_t DataMember::bit_width() const
{
    return record().bit_width;
}

uint32_t DataMember::declared_bit_width() const
{
    uint32_t width = bit_width();
    if (width)
        width = std::max(width, symbol_attributes().declared_width);
    return width;
}

uint8_t DataMember::bit_shift() const
{
    return record().bit_shift;
}

Optional<Class> DataMember::anonymous_class() const
{
    auto c = type().as_class();
    if (!c || !(name() == Name(0)))
        return none_value;
    auto object = c->anonymous_object();
    if (!object || !(*object == Declaration(*this)))
        return none_value;
    return c;
}

bool DataMember::is_anonymous_union() const
{
    auto c = anonymous_class();
    return c && c->key() == ClassKey::Union;
}

bool DataMember::has_variant_initializer() const
{
    if (has_default_initializer())
        return true;
    auto c = anonymous_class();
    if (!c)
        return false;
    bool found = false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            found = found || member->has_variant_initializer();
    return found;
}

Type DataMember::element_type() const
{
    return type().element_type();
}

bool DataMember::is_overlapping() const
{
    return symbol_attributes().no_unique_address && type().as_class();
}

bool DataMember::is_packed_bit_field() const
{
    if (!bit_width())
        return false;
    if (symbol_attributes().packed || symbol_attributes().alignment)
        return true;
    SymbolAttributes of_class = scope().owner()->symbol_attributes();
    return of_class.packed || of_class.alignment_limit;
}

bool DataMember::is_pod_for_layout() const
{
    auto inner = element_type().as_class();
    /* C++03's POD-struct has no "non-static data members of type ...
       reference".  [impl.clang]: an _Atomic type is no POD of C++03's */
    return !element_type().as_reference() && !element_type().as_atomic() &&
           (!inner || inner->is_pod_for_layout());
}

Optional<DataMember> designated_bit_field(Expression lvalue)
{
    /* (the kind asked once a step: every read of an lvalue comes here) */
    ExpressionKind kind = lvalue.kind();
    for (;;) {
        if (kind == ExpressionKind::Assignment) {
            lvalue = lvalue.assigned_object();
        } else if (kind == ExpressionKind::Comma && !lvalue.is_prvalue()) {
            lvalue = lvalue.right();
        } else if (kind == ExpressionKind::Name) {
            /* [dcl.struct.bind]/5: a structured binding of a bit-field */
            auto variable = lvalue.named().as_variable();
            if (!variable || !variable->binding())
                break;
            lvalue = *variable->binding();
        } else {
            break;
        }
        kind = lvalue.kind();
    }
    if (kind != ExpressionKind::Member)
        return none_value;
    DataMember member = lvalue.accessed_member();
    if (!member.bit_width())
        return none_value;
    return member;
}

bool designates_bit_field(Expression glvalue)
{
    if (glvalue.is_prvalue())
        return false;
    if (glvalue.kind() == ExpressionKind::Conditional)
        return designates_bit_field(glvalue.if_true()) ||
               designates_bit_field(glvalue.if_false());
    if (glvalue.kind() == ExpressionKind::Comma)
        return designates_bit_field(glvalue.right());
    if (glvalue.kind() == ExpressionKind::Assignment)
        return designates_bit_field(glvalue.assigned_object());
    return static_cast<bool>(designated_bit_field(glvalue));
}

bool designates_lane(Expression glvalue)
{
    switch (glvalue.kind()) {
    /* [dcl.struct.bind]: a structured binding of one */
    case ExpressionKind::Name: {
        auto variable = glvalue.named().as_variable();
        return variable && variable->binding() &&
               designates_lane(*variable->binding());
    }
    case ExpressionKind::VectorElement:
        return true;
    case ExpressionKind::Assignment:
        return designates_lane(glvalue.assigned_object());
    case ExpressionKind::Comma:
        return !glvalue.is_prvalue() && designates_lane(glvalue.right());
    case ExpressionKind::Conditional:
        return !glvalue.is_prvalue() && (designates_lane(glvalue.if_true()) ||
                                         designates_lane(glvalue.if_false()));
    default:
        return false;
    }
}

Optional<Expression> DataMember::default_initializer() const
{
    if (!record().initializer &&
        initializer_instantiation() != Instantiation::NotBegun)
        if (auto origin = Declaration(*this).instantiated_from())
            return origin->as_data_member()->default_initializer();
    return handle<Expression>(*home, record().initializer);
}

Optional<Expression>
DataMember::initializer_in(Optional<Function> constructor) const
{
    DeclarationIndex in;
    if (constructor)
        in = constructor->index();
    auto bound = kept_in(home->bound_initializers, {index(), in});
    if (bound)
        return Expression(*home, *bound);
    return default_initializer();
}

bool DataMember::has_default_initializer() const
{
    return default_initializer() ||
           initializer_instantiation() != Instantiation::NotBegun;
}

Instantiation DataMember::initializer_instantiation() const
{
    Instantiation state = record().instantiation;
    if (hack_sema && state == Instantiation::Defining && hack_wait(hack_key(HackKind::Member, slot.hashed())))
        state = std::atomic_ref(const_cast<Instantiation &>(record().instantiation)).load(std::memory_order_acquire);
    return state;
}

Type DataMember::type() const
{
    return Type::bound(*home, record().type);
}

Optional<TemplateParameterPosition>
Declaration::template_parameter_position() const
{
    if (kind() != DeclarationKind::TemplateParameter)
        return none_value;
    return template_parameter().position;
}

TemplateParameter Declaration::template_parameter() const
{
    return home->template_parameters[home->declarations[slot]
                                         .detail.template_parameter_record()];
}

Type Type::template_parameter(Storage &storage,
                              TemplateParameterPosition position)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::TemplateTypeParameter,
                           .bound = position.packed()});
    return bound(storage, StoredType::compound(made));
}

Type Type::dependent(Storage &storage)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::Dependent});
    return bound(storage, StoredType::compound(made));
}

Type Type::decltype_auto(Storage &storage)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::DecltypeAuto});
    return bound(storage, StoredType::compound(made));
}

static bool constrained_kind(CompoundKind kind)
{
    return kind == CompoundKind::ConstrainedPlaceholder ||
           kind == CompoundKind::DependentConstrainedPlaceholder;
}

Type Type::constrained_placeholder(Storage &storage, Type base,
                                   SpecializationIndex written, bool dependent)
{
    CompoundKind kind = CompoundKind::ConstrainedPlaceholder;
    if (dependent)
        kind = CompoundKind::DependentConstrainedPlaceholder;
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = kind,
        .element = base.stored(),
        .bound = TypeInterner::bound_specialization(written)});
    return bound(storage, StoredType::compound(made));
}

Optional<SpecializationIndex> Type::placeholder_constraint() const
{
    auto record = stored_.compound_record();
    if (!record || !constrained_kind(home->compound_types[*record].kind))
        return none_value;
    return TypeInterner::specialization_of_bound(
        home->compound_types[*record].bound);
}

Optional<Template> Type::placeholder_concept() const
{
    auto written = placeholder_constraint();
    if (!written)
        return none_value;
    return Specialization(*home, *written).of();
}

bool Type::is_placeholder() const
{
    if (stored_.form == TypeForm::Fundamental)
        return stored_.which() == FundamentalType::None;
    auto record = stored_.compound_record();
    if (!record || !constrained_kind(home->compound_types[*record].kind))
        return false;
    StoredType base = home->compound_types[*record].element;
    return base.form == TypeForm::Fundamental;
}

bool Type::is_decltype_auto() const
{
    auto record = stored_.compound_record();
    if (!record)
        return false;
    const CompoundTypeRecord &held = home->compound_types[*record];
    if (!constrained_kind(held.kind))
        return held.kind == CompoundKind::DecltypeAuto;
    return held.element.form != TypeForm::Fundamental;
}

bool Type::has_placeholder() const
{
    if (is_placeholder() || is_decltype_auto() || as_deduced_class())
        return true;
    if (auto pointer = as_pointer())
        return pointer->pointee().has_placeholder();
    if (auto reference = as_reference())
        return reference->referred().has_placeholder();
    if (auto array = as_array())
        return array->element().has_placeholder();
    if (auto member = as_member_pointer())
        return member->member_type().has_placeholder();
    if (auto atomic = as_atomic())
        return atomic->value().has_placeholder();
    auto function = as_function_type();
    return function && function->return_type().has_placeholder();
}

bool Type::is_variably_sized() const
{
    Type t = *this;
    while (auto array = t.as_array()) {
        if (array->is_variable())
            return true;
        t = array->element();
    }
    return false;
}

bool Type::is_variably_modified() const
{
    Type t = *this;
    for (;;) {
        if (t.is_variably_sized())
            return true;
        if (auto array = t.as_array())
            t = array->element();
        else if (auto pointer = t.as_pointer())
            t = pointer->pointee();
        else if (auto reference = t.as_reference())
            t = reference->referred();
        else if (auto member = t.as_member_pointer())
            t = member->member_type();
        else if (auto function = t.as_function_type())
            t = function->return_type();
        else
            return false;
    }
}

bool Type::is_instantiation_dependent() const
{
    if (is_dependent())
        return true;
    Type t = *this;
    for (;;) {
        if (auto function = t.as_function_type()) {
            for (Type parameter : function->parameter_types())
                if (parameter.is_instantiation_dependent())
                    return true;
            t = function->return_type();
        } else if (auto array = t.as_array())
            t = array->element();
        else if (auto pointer = t.unqualified().as_pointer())
            t = pointer->pointee();
        else if (auto reference = t.as_reference())
            t = reference->referred();
        else if (auto member = t.as_member_pointer()) {
            if (member->class_type().is_instantiation_dependent())
                return true;
            t = member->member_type();
        } else
            break;
    }
    if (auto c = t.as_class())
        return c->is_pattern();
    auto enumeration = t.as_enumeration();
    return enumeration && enumeration->is_pattern();
}

Type Type::dependent_specialization(Storage &storage,
                                    SpecializationIndex specialization)
{
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::DependentSpecialization,
        .bound = TypeInterner::bound_specialization(specialization)});
    return bound(storage, StoredType::compound(made));
}

Optional<Specialization> Type::dependent_specialization() const
{
    auto index = as_dependent_specialization();
    if (!index)
        return none_value;
    return Specialization(*home, *index);
}

Type Type::dependent_name(Storage &storage, Type qualifier, Name name,
                          Optional<SpecializationIndex> arguments,
                          ElaboratedKeyword keyword)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::DependentName,
                           .element = qualifier.stored(),
                           .bound = name.packed()});
    if (arguments)
        made = storage.compound_types.intern(CompoundTypeRecord{
            .kind = CompoundKind::DependentTemplateId,
            .element = StoredType::compound(made),
            .bound = TypeInterner::bound_specialization(*arguments)});
    if (keyword != ElaboratedKeyword::None)
        made = storage.compound_types.intern(
            CompoundTypeRecord{.kind = CompoundKind::DependentElaborated,
                               .element = StoredType::compound(made),
                               .bound = static_cast<uint32_t>(keyword)});
    return bound(storage, StoredType::compound(made));
}

Type Type::transformation(Storage &storage, TypeTransformation which,
                          Type operand)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::Transformation,
                           .element = operand.stored(),
                           .bound = static_cast<uint32_t>(which)});
    return bound(storage, StoredType::compound(made));
}

Type Type::deduced_class(Storage &storage, DeclarationIndex of)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::DeducedClass,
                           .bound = TypeInterner::bound_template(of)});
    return bound(storage, StoredType::compound(made));
}

Optional<Type::TransformationParts> Type::as_transformation() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::Transformation)
        return none_value;
    return TransformationParts{.operand = bound(*home, r.element),
                               .which =
                                   static_cast<TypeTransformation>(r.bound)};
}

Optional<Type::DependentNameParts> Type::as_dependent_name() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord *r = &home->compound_types[*record];
    Optional<SpecializationIndex> arguments;
    ElaboratedKeyword keyword = ElaboratedKeyword::None;
    if (r->kind == CompoundKind::DependentElaborated) {
        keyword = static_cast<ElaboratedKeyword>(r->bound);
        r = &home->compound_types[*r->element.compound_record()];
    }
    if (r->kind == CompoundKind::DependentTemplateId) {
        arguments = TypeInterner::specialization_of_bound(r->bound);
        r = &home->compound_types[*r->element.compound_record()];
    }
    if (r->kind != CompoundKind::DependentName)
        return none_value;
    return DependentNameParts{.qualifier = bound(*home, r->element),
                              .name = Name(r->bound),
                              .arguments = arguments,
                              .keyword = keyword};
}

Optional<Specialization> Type::dependent_name_arguments() const
{
    auto parts = as_dependent_name();
    if (!parts || !parts->arguments)
        return none_value;
    return Specialization(*home, *parts->arguments);
}

Type Type::dependent_decltype(Storage &storage, ExpressionIndex operand)
{
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::DependentDecltype,
                           .bound = TypeInterner::bound_expression(operand)});
    return bound(storage, StoredType::compound(made));
}

Optional<ExpressionIndex> Type::as_dependent_decltype() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::DependentDecltype)
        return none_value;
    return TypeInterner::expression_of_bound(r.bound);
}

Type Type::pack_indexed(Storage &storage, Type pattern, ExpressionIndex index)
{
    VCHECK(!pattern.home || pattern.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::PackIndexed,
                           .element = pattern.stored_,
                           .bound = TypeInterner::bound_expression(index)});
    return bound(storage, StoredType::compound(made));
}

Optional<Type> Type::as_pack_indexed() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::PackIndexed)
        return none_value;
    return bound(*home, r.element);
}

ExpressionIndex Type::pack_index() const
{
    return TypeInterner::expression_of_bound(
        home->compound_types[*stored_.compound_record()].bound);
}

Optional<Declaration> Specialization::argument_referent(uint32_t i) const
{
    if (argument_type(i).as_member_pointer())
        return MemberPointerValue::member(*home, argument(i).kept());
    ConstantAddress address = ConstantAddress::from_value(argument(i).kept());
    if (address.base() != ConstantAddress::Base::Variable &&
        address.base() != ConstantAddress::Base::Function)
        return {};
    return Declaration(*home, address.declaration());
}

Template Template::origin() const
{
    Template from = *this;
    while (auto pattern = from.instantiated_from())
        from = *pattern->as_template();
    return from;
}

Template Template::constraints_written() const
{
    Template from = *this;
    for (;;) {
        for (Storage::SpecializedHead one : home->specialized_heads)
            if (one.of == from.index())
                return {*home, one.head};
        auto pattern = from.instantiated_from();
        if (!pattern)
            return from;
        from = *pattern->as_template();
    }
}

Template Template::definition() const
{
    auto by = template_record(*home, slot).defined_by;
    if (!by)
        return *this;
    return {*home, *by};
}

Template Specialization::argument_template(uint32_t i) const
{
    return {*home, argument(i).template_index()};
}

bool Specialization::typed_argument(uint32_t i) const
{
    Template of = this->of();
    if (i >= of.parameter_count())
        return false;
    TemplateParameter parameter = of.parameter(i);
    if (parameter.kind != TemplateParameterKind::NonType)
        return false;
    Type type = Type::bound(*home, parameter.type);
    if (auto pattern = type.as_pack_expansion())
        type = *pattern;
    return type.has_placeholder();
}

Specialization Specialization::elements(uint32_t i) const
{
    return {*home, argument(i).pack()};
}

Type Type::block_pointer_to(Storage &storage, Type function)
{
    VCHECK(!function.home || function.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::BlockPointer, .element = function.stored_});
    return bound(storage, StoredType::compound(made));
}

Optional<Type> Type::as_block_pointer() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::BlockPointer)
        return none_value;
    return bound(*home, r.element);
}

Type Type::pack_expansion(Storage &storage, Type pattern)
{
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::PackExpansion, .element = pattern.stored()});
    return bound(storage, StoredType::compound(made));
}

Optional<Type> Type::as_pack_expansion() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::PackExpansion)
        return none_value;
    return bound(*home, r.element);
}

Optional<TemplateParameterPosition> Type::as_template_parameter() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    const CompoundTypeRecord &r = home->compound_types[*record];
    if (r.kind != CompoundKind::TemplateTypeParameter)
        return none_value;
    return TemplateParameterPosition::unpacked(r.bound);
}

Optional<MemberAssertion> Declaration::as_static_assert() const
{
    if (kind() != DeclarationKind::StaticAssert)
        return none_value;
    const auto &record = variable_record(*home, slot);
    return MemberAssertion{.condition = {*home, *record.initializer},
                           .written = static_cast<uint32_t>(record.value)};
}

Optional<DependentFriend> Declaration::as_dependent_friend() const
{
    if (kind() != DeclarationKind::Friend)
        return none_value;
    const auto &record =
        home->dependent_friends[home->declarations[slot]
                                    .detail.dependent_friend_record()];
    DependentFriend friend_{.qualified = record.qualified,
                            .written = record.written,
                            .written_token = record.written_token,
                            .arguments = record.arguments.count,
                            .inline_ = record.inline_};
    if (record.type)
        friend_.type = Type::bound(*home, *record.type);
    if (record.qualifier)
        friend_.qualifier = Type::bound(*home, *record.qualifier);
    if (record.pattern)
        friend_.pattern = Declaration(*home, *record.pattern).as_function();
    if (record.region)
        friend_.region = Scope(*home, *record.region);
    return friend_;
}

TemplateArgument Declaration::friend_argument(uint32_t i) const
{
    Run<TemplateArgument> run =
        home->dependent_friends[home->declarations[slot]
                                    .detail.dependent_friend_record()]
            .arguments;
    check_element(i < run.count);
    return home->template_arguments[run.first.after(i)];
}

/* (its flags, the bits of its record's value: typename_, constructor,
   resolved) */
Optional<BaseUsing> Declaration::as_base_using() const
{
    if (kind() != DeclarationKind::BaseUsing)
        return none_value;
    const auto &record = variable_record(*home, slot);
    return BaseUsing{.qualifier = Type::bound(*home, record.type),
                     .typename_ = (record.value & 1) != 0,
                     .constructors = (record.value & 2) != 0,
                     .resolved = (record.value & 4) != 0,
                     .if_exists = (record.value & 8) != 0};
}

Optional<BaseUsing> LookupResult::base_using() const
{
    for (Declaration d : *this)
        if (auto using_ = d.as_base_using())
            return using_;
    return none_value;
}

Type Type::of_class(Declaration declared)
{
    return bound(*declared.record_storage(),
                 StoredType::of_class(declared.index()));
}

Type Type::pointer_to(Storage &storage, Type pointee)
{
    /* the record holds the pointee as its storage's: a type of another
       storage would mean another declaration there */
    VCHECK(!pointee.home || pointee.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::Pointer, .element = pointee.stored_});
    return bound(storage, StoredType::compound(made));
}

Type Type::member_pointer_to(Storage &storage, Type class_, Type member)
{
    VCHECK(!class_.home || class_.home == &storage);
    VCHECK(!member.home || member.home == &storage);
    CompoundTypeIndex of = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::ParameterTypeLink, .element = class_.stored_});
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::MemberPointer,
                           .element = member.stored_,
                           .bound = TypeInterner::link_to(of)});
    return bound(storage, StoredType::compound(made));
}

Optional<MemberPointerType> Type::compound_as_member_pointer() const
{
    auto record = stored_.compound_record();
    if (!record ||
        home->compound_types[*record].kind != CompoundKind::MemberPointer)
        return none_value;
    return MemberPointerType(*this);
}

Type MemberPointerType::class_type() const
{
    const Storage &storage = *pointer.home;
    uint32_t link =
        storage.compound_types[*pointer.stored_.compound_record()].bound;
    return Type::bound(
        storage, storage.compound_types[TypeInterner::linked(link)].element);
}

Type MemberPointerType::member_type() const
{
    const Storage &storage = *pointer.home;
    return Type::bound(
        storage,
        storage.compound_types[*pointer.stored_.compound_record()].element);
}

Type Type::complex_of(Storage &storage, Type part)
{
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::Complex, .element = part.stored_});
    return bound(storage, StoredType::compound(made));
}

Optional<ComplexType> Type::compound_as_complex() const
{
    auto record = stored_.compound_record();
    if (!record || home->compound_types[*record].kind != CompoundKind::Complex)
        return none_value;
    return ComplexType(*this);
}

Type ComplexType::part() const
{
    const Storage &storage = *complex.home;
    return Type::bound(
        storage,
        storage.compound_types[*complex.stored_.compound_record()].element);
}

Type Type::atomic_of(Storage &storage, Type value)
{
    VCHECK(!value.home || value.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::Atomic, .element = value.stored_});
    return bound(storage, StoredType::compound(made));
}

Optional<AtomicType> Type::compound_as_atomic() const
{
    auto record = stored_.compound_record();
    if (!record || home->compound_types[*record].kind != CompoundKind::Atomic)
        return none_value;
    return AtomicType(*this);
}

Type AtomicType::value() const
{
    const Storage &storage = *atomic.home;
    return Type::bound(
        storage,
        storage.compound_types[*atomic.stored_.compound_record()].element);
}

Type Type::loaded_type() const
{
    if (auto atomic = as_atomic(); atomic && !atomic->value().as_class())
        return atomic->value();
    /* (an array's qualification is its elements') */
    if (as_array())
        return *this;
    return unqualified();
}

Type Type::element_type() const
{
    Type element = *this;
    while (auto array = element.as_array())
        element = array->element();
    return element;
}

bool Type::has_no_elements() const
{
    Type type = *this;
    while (auto array = type.as_array()) {
        if (array->has_bound() && !array->bound())
            return true;
        type = array->element();
    }
    return false;
}

bool Type::is_array_of_unknown_bound() const
{
    auto array = as_array();
    return array && !array->has_bound() && !array->has_dependent_bound() &&
           !array->is_variable();
}

bool Type::is_destroyed_nontrivially() const
{
    auto class_ = element_type().as_class();
    return class_ && class_->has_nontrivial_destructor();
}

Type Type::without_reference() const
{
    if (auto reference = as_reference())
        return reference->referred();
    return *this;
}

Type Type::matrix_of(Storage &storage, Type column, uint32_t columns)
{
    VCHECK(!column.home || column.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::Matrix,
                           .element = column.stored_,
                           .bound = columns});
    return bound(storage, StoredType::compound(made));
}

Optional<Type> Type::matrix_column() const
{
    auto record = stored_.compound_record();
    if (!record || home->compound_types[*record].kind != CompoundKind::Matrix)
        return none_value;
    return bound(*home, home->compound_types[*record].element);
}

uint32_t Type::matrix_columns() const
{
    return home->compound_types[*stored_.compound_record()].bound;
}

/* the form of a vector type whose size is known */
static constexpr CompoundKind compound_kind(VectorKind kind)
{
    switch (kind) {
    case VectorKind::Extended:
        return CompoundKind::ExtendedVector;
    case VectorKind::Neon:
        return CompoundKind::NeonVector;
    case VectorKind::NeonPolynomial:
        return CompoundKind::NeonPolynomialVector;
    case VectorKind::Gnu:
        break;
    }
    return CompoundKind::Vector;
}

Type Type::vector_of(Storage &storage, Type element, uint32_t lanes,
                     VectorKind kind)
{
    VCHECK(!element.home || element.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = compound_kind(kind),
                           .element = element.stored_,
                           .bound = lanes});
    return bound(storage, StoredType::compound(made));
}

Type Type::dependent_vector_of(Storage &storage, Type element,
                               ExpressionIndex size, bool extended)
{
    VCHECK(!element.home || element.home == &storage);
    CompoundKind kind = CompoundKind::DependentVector;
    if (extended)
        kind = CompoundKind::DependentExtendedVector;
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = kind,
                           .element = element.stored_,
                           .bound = TypeInterner::bound_expression(size)});
    return bound(storage, StoredType::compound(made));
}

Type Type::dependent_bit_int(Storage &storage, ExpressionIndex width,
                             bool is_unsigned)
{
    FundamentalType sign = FundamentalType::Int;
    if (is_unsigned)
        sign = FundamentalType::UnsignedInt;
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::DependentBitInt,
                           .element = Type::fundamental(sign).stored_,
                           .bound = TypeInterner::bound_expression(width)});
    return bound(storage, StoredType::compound(made));
}

bool Type::is_dependent_bit_int() const
{
    auto record = stored_.compound_record();
    return record &&
           home->compound_types[*record].kind == CompoundKind::DependentBitInt;
}

ExpressionIndex Type::bit_int_width_expression() const
{
    return TypeInterner::expression_of_bound(
        home->compound_types[*stored_.compound_record()].bound);
}

bool Type::bit_int_expression_unsigned() const
{
    StoredType sign = home->compound_types[*stored_.compound_record()].element;
    return Type::bound(*home, sign).fundamental_type() ==
           FundamentalType::UnsignedInt;
}

Optional<VectorType> Type::compound_as_vector() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    CompoundKind kind = home->compound_types[*record].kind;
    if (kind != CompoundKind::Vector && kind != CompoundKind::ExtendedVector &&
        kind != CompoundKind::NeonVector &&
        kind != CompoundKind::NeonPolynomialVector &&
        kind != CompoundKind::DependentVector &&
        kind != CompoundKind::DependentExtendedVector)
        return none_value;
    return VectorType(*this);
}

Type VectorType::element() const
{
    const Storage &storage = *vector.home;
    return Type::bound(
        storage,
        storage.compound_types[*vector.stored_.compound_record()].element);
}

uint32_t VectorType::lanes() const
{
    if (has_dependent_size())
        return 0;
    return vector.home->compound_types[*vector.stored_.compound_record()].bound;
}

VectorKind VectorType::kind() const
{
    switch (
        vector.home->compound_types[*vector.stored_.compound_record()].kind) {
    case CompoundKind::ExtendedVector:
    case CompoundKind::DependentExtendedVector:
        return VectorKind::Extended;
    case CompoundKind::NeonVector:
        return VectorKind::Neon;
    case CompoundKind::NeonPolynomialVector:
        return VectorKind::NeonPolynomial;
    default:
        return VectorKind::Gnu;
    }
}

bool VectorType::is_extended() const
{
    return kind() == VectorKind::Extended;
}

bool VectorType::has_dependent_size() const
{
    CompoundKind kind =
        vector.home->compound_types[*vector.stored_.compound_record()].kind;
    return kind == CompoundKind::DependentVector ||
           kind == CompoundKind::DependentExtendedVector;
}

ExpressionIndex VectorType::dependent_size() const
{
    return TypeInterner::expression_of_bound(
        vector.home->compound_types[*vector.stored_.compound_record()].bound);
}

Type Type::reference_to(Storage &storage, Type referred, bool lvalue)
{
    VCHECK(!referred.home || referred.home == &storage);
    /* [dcl.ref]/6: "an attempt to create the type 'lvalue reference to cv
       TR' creates the type 'lvalue reference to T', while an attempt to
       create the type 'rvalue reference to cv TR' creates the type TR" */
    if (auto inner = referred.as_reference()) {
        if (!lvalue)
            return inner->type().unqualified();
        return reference_to(storage, inner->referred(), true);
    }
    CompoundKind kind = CompoundKind::RvalueReference;
    if (lvalue)
        kind = CompoundKind::LvalueReference;
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = kind, .element = referred.stored_});
    return bound(storage, StoredType::compound(made));
}

Optional<Class> Type::as_class() const
{
    auto declared = stored_.class_declaration();
    if (!declared)
        return none_value;
    return Declaration(*home, *declared).as_class();
}

bool Type::is_narrow_pointer() const
{
    auto pointer = as_pointer();
    return pointer && home->narrow_pointers &&
           pointer->pointee().element_type().qualifiers().space ==
               CvQualifiers::narrow;
}

bool Type::changes_width(Type other) const
{
    return is_narrow_pointer() != other.is_narrow_pointer();
}

Optional<PointerType> Type::compound_as_pointer() const
{
    auto record = stored_.compound_record();
    if (!record || home->compound_types[*record].kind != CompoundKind::Pointer)
        return none_value;
    return PointerType(*this);
}

Type Type::array_of(Storage &storage, Type element, uint64_t n)
{
    VCHECK(!element.home || element.home == &storage);
    if (n > UINT32_MAX) {
        CompoundTypeIndex wide = storage.compound_types.intern(
            CompoundTypeRecord{.kind = CompoundKind::WideArray,
                               .element = element.stored_,
                               .bound = storage.compound_types.wide_bound(n)});
        return Type::bound(storage, StoredType::compound(wide));
    }
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::Array,
                           .element = element.stored_,
                           .bound = static_cast<uint32_t>(n)});
    return Type::bound(storage, StoredType::compound(made));
}

Type Type::qualified_in(Storage &storage, Type type, CvQualifiers added)
{
    /* [dcl.fct]/9: cv-qualification "on top of the function type": "the
       cv-qualifiers are ignored" (clang: a warning, which sema has none
       of) */
    if (type.as_function_type())
        return type;
    auto array = type.as_array();
    if (!array)
        return type.qualified(added);
    Type element = qualified_in(storage, array->element(), added);
    if (array->has_bound())
        return array_of(storage, element, array->bound());
    if (array->has_dependent_bound())
        return array_of_dependent_bound(storage, element,
                                        array->dependent_bound());
    if (array->is_variable())
        return array_of_variable_bound(storage, element,
                                       array->variable_bound());
    if (array->has_dependent_bound())
        return array_of_dependent_bound(storage, element,
                                        array->dependent_bound());
    return array_of_unknown_bound(storage, element);
}

Type Type::array_of_unknown_bound(Storage &storage, Type element)
{
    VCHECK(!element.home || element.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(CompoundTypeRecord{
        .kind = CompoundKind::ArrayOfUnknownBound, .element = element.stored_});
    return Type::bound(storage, StoredType::compound(made));
}

Type Type::array_of_variable_bound(Storage &storage, Type element,
                                   ExpressionIndex bound)
{
    VCHECK(!element.home || element.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::VariableLengthArray,
                           .element = element.stored_,
                           .bound = TypeInterner::bound_expression(bound)});
    return Type::bound(storage, StoredType::compound(made));
}

Type Type::array_of_dependent_bound(Storage &storage, Type element,
                                    ExpressionIndex bound)
{
    VCHECK(!element.home || element.home == &storage);
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::DependentBoundArray,
                           .element = element.stored_,
                           .bound = TypeInterner::bound_expression(bound)});
    return Type::bound(storage, StoredType::compound(made));
}

Type Type::function_of(Storage &storage, Type returns,
                       CheckedSpan<const Type> parameters,
                       FunctionQualifiers qualifiers,
                       Optional<ExpressionIndex> condition)
{
    VCHECK(!returns.home || returns.home == &storage);
    /* the links from the last parameter's: each names the next */
    uint32_t next = 0;
    for (uint32_t i = parameters.size(); i-- > 0;) {
        VCHECK(!parameters[i].home || parameters[i].home == &storage);
        CompoundTypeIndex link = storage.compound_types.intern(
            CompoundTypeRecord{.kind = CompoundKind::ParameterTypeLink,
                               .element = parameters[i].stored_,
                               .bound = next});
        next = TypeInterner::link_to(link);
    }
    qualifiers.dependent_noexcept = condition.has_value();
    if (condition) {
        CompoundTypeRecord head{.kind = CompoundKind::DependentExceptionLink,
                                .bound =
                                    TypeInterner::bound_expression(*condition)};
        if (next)
            head.element = StoredType::compound(TypeInterner::linked(next));
        next = TypeInterner::link_to(storage.compound_types.intern(head));
    }
    CompoundTypeIndex made = storage.compound_types.intern(
        CompoundTypeRecord{.kind = CompoundKind::Function,
                           .function = qualifiers,
                           .element = returns.stored_,
                           .bound = next});
    return Type::bound(storage, StoredType::compound(made));
}

Optional<FunctionType> Type::compound_as_function_type() const
{
    auto record = stored_.compound_record();
    if (!record || home->compound_types[*record].kind != CompoundKind::Function)
        return none_value;
    return FunctionType(*this);
}

bool Type::is_undeduced() const
{
    auto record = stored_.compound_record();
    return record &&
           home->compound_types[*record].kind == CompoundKind::Dependent;
}

Type FunctionType::return_type() const
{
    const Storage &storage = *function.home;
    return Type::bound(
        storage,
        storage.compound_types[*function.stored_.compound_record()].element);
}

FunctionQualifiers FunctionType::qualifiers() const
{
    const Storage &storage = *function.home;
    return storage.compound_types[*function.stored_.compound_record()].function;
}

Type FunctionType::with_qualifiers(Storage &storage,
                                   FunctionQualifiers given) const
{
    CompoundTypeRecord record =
        storage.compound_types[*function.stored_.compound_record()];
    /* (without the expression: its link is passed over) */
    if (record.function.dependent_noexcept && !given.dependent_noexcept) {
        const CompoundTypeRecord &head =
            storage.compound_types[TypeInterner::linked(record.bound)];
        record.bound = 0;
        if (auto first = head.element.compound_record())
            record.bound = TypeInterner::link_to(*first);
    }
    record.function = given;
    return Type::bound(
        storage, StoredType::compound(storage.compound_types.intern(record)));
}

Type FunctionType::without_noexcept(Storage &storage) const
{
    FunctionQualifiers given = qualifiers();
    given.non_throwing = false;
    return with_qualifiers(storage, given);
}

FunctionType::ParameterTypes FunctionType::parameter_types() const
{
    const Storage &storage = *function.home;
    const CompoundTypeRecord &record =
        storage.compound_types[*function.stored_.compound_record()];
    if (!record.function.dependent_noexcept)
        return {&storage, record.bound};
    auto first = storage.compound_types[TypeInterner::linked(record.bound)]
                     .element.compound_record();
    if (!first)
        return {&storage, 0};
    return {&storage, TypeInterner::link_to(*first)};
}

ExpressionIndex FunctionType::dependent_exception() const
{
    const Storage &storage = *function.home;
    const CompoundTypeRecord &record =
        storage.compound_types[*function.stored_.compound_record()];
    VCHECK(record.function.dependent_noexcept);
    return TypeInterner::expression_of_bound(
        storage.compound_types[TypeInterner::linked(record.bound)].bound);
}

Type FunctionType::ParameterTypes::Iterator::operator*() const
{
    return Type::bound(
        *storage, storage->compound_types[TypeInterner::linked(link)].element);
}

FunctionType::ParameterTypes::Iterator &
FunctionType::ParameterTypes::Iterator::operator++()
{
    link = storage->compound_types[TypeInterner::linked(link)].bound;
    return *this;
}

Optional<ArrayType> Type::compound_as_array() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    CompoundKind kind = home->compound_types[*record].kind;
    if (kind != CompoundKind::Array && kind != CompoundKind::WideArray &&
        kind != CompoundKind::ArrayOfUnknownBound &&
        kind != CompoundKind::VariableLengthArray &&
        kind != CompoundKind::DependentBoundArray)
        return none_value;
    return ArrayType(*this);
}

CvQualifiers Type::compound_qualifiers() const
{
    if (auto array = as_array())
        return array->element().qualifiers();
    return stored_.cv;
}

Type Type::compound_qualified(CvQualifiers added, bool keep) const
{
    /* (an array's qualified type is another record, which a Type, whose
       storage is read only, cannot make: Context::qualified does) */
    VCHECK(!as_array());
    Type type = *this;
    type.stored_.cv = {};
    if (keep)
        type.stored_.cv = stored_.cv | added;
    return type;
}

Type ArrayType::element() const
{
    const Storage &storage = *array.home;
    return Type::bound(
        storage,
        storage.compound_types[*array.stored_.compound_record()].element);
}

bool ArrayType::has_bound() const
{
    const Storage &storage = *array.home;
    CompoundKind kind =
        storage.compound_types[*array.stored_.compound_record()].kind;
    return kind == CompoundKind::Array || kind == CompoundKind::WideArray;
}

bool ArrayType::is_variable() const
{
    const Storage &storage = *array.home;
    return storage.compound_types[*array.stored_.compound_record()].kind ==
           CompoundKind::VariableLengthArray;
}

ExpressionIndex ArrayType::variable_bound() const
{
    const Storage &storage = *array.home;
    return TypeInterner::expression_of_bound(
        storage.compound_types[*array.stored_.compound_record()].bound);
}

bool ArrayType::has_dependent_bound() const
{
    const Storage &storage = *array.home;
    return storage.compound_types[*array.stored_.compound_record()].kind ==
           CompoundKind::DependentBoundArray;
}

ExpressionIndex ArrayType::dependent_bound() const
{
    const Storage &storage = *array.home;
    return TypeInterner::expression_of_bound(
        storage.compound_types[*array.stored_.compound_record()].bound);
}

uint64_t ArrayType::bound() const
{
    const Storage &storage = *array.home;
    const CompoundTypeRecord &record =
        storage.compound_types[*array.stored_.compound_record()];
    if (record.kind == CompoundKind::WideArray)
        return storage.compound_types.wide_bound_at(record.bound);
    return record.bound;
}

Optional<ReferenceType> Type::compound_as_reference() const
{
    auto record = stored_.compound_record();
    if (!record)
        return none_value;
    CompoundKind kind = home->compound_types[*record].kind;
    if (kind != CompoundKind::LvalueReference &&
        kind != CompoundKind::RvalueReference)
        return none_value;
    return ReferenceType(*this);
}

bool ReferenceType::is_lvalue() const
{
    const Storage &storage = *reference.home;
    return storage.compound_types[*reference.stored_.compound_record()].kind ==
           CompoundKind::LvalueReference;
}

bool Type::is_complete() const
{
    if (auto c = as_class())
        return c->is_defined();
    /* [dcl.enum]/6: "An enumeration whose underlying type is fixed is an
       incomplete type from its point of declaration to immediately after
       its enum-base (if any), at which point it becomes a complete type",
       one whose underlying type is not fixed after "the closing } of its
       enum-specifier" (a type of it is made once its underlying type is
       known: complete) */
    if (auto e = as_enumeration())
        return e->underlying_type() != FundamentalType::None ||
               e->is_dependent();
    /* [basic.types]/5: "an array of unknown bound or of incomplete
       element type, is an incompletely-defined object type" */
    if (auto array = as_array())
        return (array->has_bound() || array->is_variable()) &&
               array->element().is_complete();
    /* [basic.types]/8: a function type is no object type; [basic.def]/5
       asks completeness of objects only (a declarator of function type
       declares a function, [dcl.fct]) */
    /* [basic.compound]/3: a pointer is an object type, complete whatever
       it points to; a reference is no object type, and needs no
       complete type to be declared ([dcl.ref]/5, [basic.def]/5 asks it
       of objects) */
    return !is_void();
}

} // namespace cplusplus::sema

namespace cplusplus::sema
{

static const Storage::EnumerationRecord &
enumeration_record(const Storage &storage, DeclarationIndex declaration)
{
    return storage.enumerations[storage.declarations[declaration]
                                    .detail.enumeration_record()];
}

static const Storage::EnumeratorRecord &
enumerator_record(const Storage &storage, DeclarationIndex declaration)
{
    return storage.enumerators[storage.declarations[declaration]
                                   .detail.enumerator_record()];
}

Optional<Enumerator> Declaration::as_enumerator() const
{
    if (kind() != DeclarationKind::Enumerator)
        return none_value;
    return Enumerator(*home, slot);
}

Instantiation Enumeration::instantiation() const
{
    Instantiation state = enumeration_record(*home, slot).instantiation;
    if (hack_sema && state == Instantiation::Defining && hack_wait(hack_key(HackKind::Enumeration, slot.hashed())))
        state = std::atomic_ref(const_cast<Instantiation &>(enumeration_record(*home, slot).instantiation)).load(std::memory_order_acquire);
    return state;
}

bool Enumeration::is_scoped() const
{
    return enumeration_record(*home, slot).scoped;
}

bool Enumeration::has_fixed_underlying_type() const
{
    return enumeration_record(*home, slot).fixed;
}

FundamentalType Enumeration::underlying_type() const
{
    return enumeration_record(*home, slot).underlying;
}

unsigned Enumeration::value_bits() const
{
    return enumeration_record(*home, slot).value_bits;
}

bool Enumeration::has_signed_values() const
{
    return enumeration_record(*home, slot).signed_values;
}

FundamentalType Enumeration::promotion_type() const
{
    return enumeration_record(*home, slot).promotion;
}

Scope Enumeration::members() const
{
    return {*home, enumeration_record(*home, slot).members};
}

Enumeration::Enumerators Enumeration::enumerators() const
{
    const Storage::EnumerationRecord &e = enumeration_record(*home, slot);
    return {home, e.first, e.count};
}

/* by its name in the scope its enumerators are declared in: the
   enumeration's own (scoped) or the one it is in (unscoped), where the
   name may be another's */
Optional<Enumerator> Enumeration::enumerator(Name name) const
{
    Scope declared_in = members();
    if (!is_scoped())
        declared_in = scope();
    auto found = declared_in.find(name);
    if (!found)
        return none_value;
    auto e = found->as_enumerator();
    if (!e || !(e->enumeration() == *this))
        return none_value;
    return e;
}

Enumerator Enumeration::Enumerators::Iterator::operator*() const
{
    return {*storage, *at};
}

Enumeration::Enumerators::Iterator &
Enumeration::Enumerators::Iterator::operator++()
{
    at = storage->declarations[*at].next;
    left--;
    return *this;
}

Enumeration Enumerator::enumeration() const
{
    return {*home, enumerator_record(*home, slot).enumeration};
}

bool Enumerator::is_dependent() const
{
    return enumerator_record(*home, slot).dependent;
}

Optional<Expression> Enumerator::initializer() const
{
    auto index = enumerator_record(*home, slot).initializer;
    if (!index)
        return none_value;
    return Expression(*home, *index);
}

bool Enumeration::is_dependent() const
{
    return home
        ->enumerations[home->declarations[slot].detail.enumeration_record()]
        .dependent;
}

Optional<Type> Enumeration::dependent_base() const
{
    const auto &record = home->enumerations[home->declarations[slot]
                                                .detail.enumeration_record()];
    if (!record.dependent_base)
        return none_value;
    return Type::bound(*home, *record.dependent_base);
}

Location Enumeration::base_where() const
{
    return enumeration_record(*home, slot).base_where.value_or(where());
}

Optional<Enumeration::RedeclaredBase>
Enumeration::redeclared_base(uint32_t i) const
{
    auto at = enumeration_record(*home, slot).redeclared_bases;
    for (; at && i; i--)
        at = home->redeclared_bases[*at].next;
    if (!at)
        return none_value;
    const RedeclaredBaseRecord &found = home->redeclared_bases[*at];
    return RedeclaredBase{.type = Type::bound(*home, found.type),
                          .where = found.where,
                          .defines = found.defines};
}

Type Enumerator::type() const
{
    Enumeration e = enumeration();
    if (e.is_defined() || e.is_dependent())
        return Type::of_enumeration(e);
    return Type::fundamental(enumerator_record(*home, slot).initial);
}

ConstantValue Enumerator::value() const
{
    const Storage::EnumeratorRecord &record = enumerator_record(*home, slot);
    if (record.wide)
        return home->wide_constants[record.value];
    return ConstantValue::of(record.value);
}

Type Type::of_enumeration(Enumeration declared)
{
    return bound(*declared.record_storage(),
                 StoredType::of_enumeration(declared.index(),
                                            declared.underlying_type()));
}

Optional<Enumeration> Type::as_enumeration() const
{
    auto declared = stored_.enumeration_declaration();
    if (!declared)
        return none_value;
    return Declaration(*home, *declared).as_enumeration();
}

bool Type::is_unscoped_enumeration() const
{
    auto e = as_enumeration();
    return e && !e->is_scoped();
}

} // namespace cplusplus::sema

} // extern "C++"
