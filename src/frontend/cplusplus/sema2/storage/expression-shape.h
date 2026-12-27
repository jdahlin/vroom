/*
 * expression-shape.h: where an expression record keeps its operands and
 * the declaration it names, by kind, in one fixed order: up to four
 * operands in fields, then a list.  Reading (Expression::operands,
 * Expression::declaration) and rebuilding a record with other operands
 * (ExpressionRebuilder) both go through it, so the order is written once.
 */
#pragma once

#include "storage.h"
#include <array>
#include <type_traits>

namespace cplusplus::sema2
{

/* `Record`: Storage::ExpressionRecord, const to read */
template <class Record> struct ExpressionShape {
    template <class T>
    using Field = std::conditional_t<std::is_const_v<Record>, const T, T>;
    std::array<Optional<Field<ExpressionIndex> &>, 4> fields;
    uint32_t field_count = 0;
    /* the operands after the fields, of a call or a dependent operation */
    Optional<Field<Run<ExpressionIndex>> &> list;
    /* the declaration it names or calls */
    Optional<Field<DeclarationIndex> &> declaration;

    void field(Field<ExpressionIndex> &operand)
    {
        fields[field_count++] = operand;
    }
};

template <class Record> ExpressionShape<Record> expression_shape(Record &record)
{
    ExpressionShape<Record> shape;
    auto &p = record.payload;
    switch (record.kind) {
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::This:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Assigned:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::Constant:
    case ExpressionKind::SizeOf:
    case ExpressionKind::VariableSize:
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Caught:
        break;
    case ExpressionKind::New:
        shape.list = p.allocating.operands;
        if (!p.allocating.form.dependent)
            shape.declaration = p.allocating.allocation;
        break;
    case ExpressionKind::Delete:
        shape.field(p.deallocating.operand);
        if (!p.deallocating.form.dependent)
            shape.declaration = p.deallocating.deallocation;
        break;
    case ExpressionKind::Destroy:
        shape.field(p.destroying.object);
        break;
    case ExpressionKind::Throw:
        if (p.throwing.given)
            shape.field(p.throwing.operand);
        break;
    case ExpressionKind::TypeId:
        if (p.identified.of_expression)
            shape.field(p.identified.operand);
        break;
    /* (its captures' initializers are its closure type's) */
    case ExpressionKind::Lambda:
    case ExpressionKind::StatementExpression:
    case ExpressionKind::LabelAddress:
        break;
    case ExpressionKind::Name:
    case ExpressionKind::Enumerator:
    case ExpressionKind::MemberAddress:
        shape.declaration = p.name.declaration;
        break;
    case ExpressionKind::LvalueToRvalue:
        shape.field(p.lvalue_to_rvalue.glvalue);
        break;
    case ExpressionKind::Conversion:
        shape.field(p.conversion.prvalue);
        break;
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
    case ExpressionKind::BitCast:
    case ExpressionKind::PostIncrement:
    case ExpressionKind::DynamicCast:
    case ExpressionKind::VariableBound:
    case ExpressionKind::BlockLiteral:
        shape.field(p.unary.glvalue);
        break;
    case ExpressionKind::Unary:
        shape.field(p.unary_operation.operand);
        break;
    case ExpressionKind::Binary:
        shape.field(p.binary.left);
        shape.field(p.binary.right);
        break;
    case ExpressionKind::Assignment:
        shape.field(p.assignment.object);
        shape.field(p.assignment.operand);
        shape.field(p.assignment.value);
        break;
    case ExpressionKind::ArrayElement:
        shape.field(p.element.array);
        break;
    case ExpressionKind::Forwarded:
        shape.field(p.unary.glvalue);
        break;
    case ExpressionKind::Property:
        shape.list = p.property.operands;
        shape.declaration = p.property.property;
        break;
    case ExpressionKind::Member:
        shape.field(p.member.object);
        shape.declaration = p.member.member;
        break;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        shape.list = p.call.arguments;
        /* (an array's aggregate names no declaration) */
        if (record.kind != ExpressionKind::Aggregate ||
            record.type.form == TypeForm::Class)
            shape.declaration = p.call.function;
        break;
    case ExpressionKind::VectorOperation:
        shape.list = p.vector.operands;
        break;
    case ExpressionKind::BracedList:
    case ExpressionKind::Await:
        shape.list = p.call.arguments;
        break;
    case ExpressionKind::Designated:
        shape.field(p.designated.clause);
        break;
    case ExpressionKind::IndirectCall:
        shape.field(p.call_through.callee);
        shape.list = p.call_through.arguments;
        break;
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::VectorElement:
    case ExpressionKind::Elementwise:
        shape.field(p.sequenced.left);
        shape.field(p.sequenced.right);
        break;
    case ExpressionKind::Conditional:
        /* (the common operand first: it is evaluated first) */
        if (p.choice.omitted)
            shape.field(p.choice.common);
        shape.field(p.choice.condition);
        shape.field(p.choice.if_true);
        shape.field(p.choice.if_false);
        break;
    case ExpressionKind::Dependent:
        shape.list = p.dependent.operands;
        break;
    case ExpressionKind::DependentMember:
        shape.field(p.member_name.object);
        break;
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
        break;
    case ExpressionKind::Requires:
        shape.list = p.requires_.list;
        break;
    case ExpressionKind::Requirement:
        if (p.requirement.kind != RequirementKind::Type)
            shape.field(p.requirement.expression);
        if (p.requirement.constrained)
            shape.field(p.requirement.constraint);
        break;
    }
    return shape;
}

} // namespace cplusplus::sema2
