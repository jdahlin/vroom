/*
 * object-representation.cpp: the builtins behind std::bit_cast
 * ([ext:clang_bit_cast], [bit.cast]) and offsetof ([ext:gnu_offsetof],
 * [support.types.layout]).
 */
#include "../class/special-members.h"
#include "constant-expression.h"
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../conversion/standard-conversions.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

Analysed<Expression> ExpressionRules::bit_cast(ClangBitCastExpression written)
{
    auto to = DeclarationRules(context).type_id(written.type_id());
    if (!to)
        return also(to.failure(), syntax::bit_cast_operand(written));
    auto operand = expression(syntax::bit_cast_operand(written));
    if (!operand)
        return operand.failure();
    return bit_cast(context.location(written), *to, *operand);
}

/* [basic.types]/9: a scalar, a trivially copyable class, an array of
   them */
static bool trivially_copyable(Context &context, Type type)
{
    type = type.element_type();
    if (auto c = type.as_class())
        return SpecialMemberRules(context).is_trivially_copyable(*c);
    return type.is_scalar() || type.as_vector();
}

/* [bit.cast]/1: the types of one size and trivially copyable; of the
   builtin errors, with clang's messages */
Analysed<Expression> ExpressionRules::bit_cast(Location at, Type to,
                                               Expression operand)
{
    if (to.is_dependent() || operand.is_type_dependent())
        return Expression(new (context) BitCastNode(at, to, operand));
    if (to.as_reference())
        return context.ill_formed(at, "bit.cast",
                                  "'__builtin_bit_cast' destination type must "
                                  "be trivially copyable");
    to = context.unqualified(to);
    if (Checked made = TemplateRules(context).complete(to); !made)
        return made.failure();
    if (!to.is_complete())
        return context.ill_formed(at, "bit.cast",
                                  "cast to incomplete type '{}'", to);
    /* (a class's or an array's bytes are read where they are) */
    if (!operand.type().as_class() && !operand.type().as_array()) {
        auto value = InitializationRules(context).pointer_value(operand);
        if (!value)
            return value.failure();
        operand = *value;
    }
    Type from = context.unqualified(operand.type());
    if (Checked made = TemplateRules(context).complete(from); !made)
        return made.failure();
    if (!from.is_complete())
        return context.ill_formed(at, "bit.cast",
                                  "incomplete type '{}' where a complete type "
                                  "is required",
                                  from);
    if (to.as_function_type())
        return context.ill_formed(at, "bit.cast",
                                  "size of '__builtin_bit_cast' source type "
                                  "'{}' does not match destination type '{}'",
                                  from, to);
    auto from_layout = context.layout(from);
    auto to_layout = context.layout(to);
    if (!from_layout || !to_layout)
        return context.not_yet(at, "ext:clang_bit_cast",
                               "__builtin_bit_cast of a type without a "
                               "layout here");
    if (from_layout->size != to_layout->size)
        return context.ill_formed(at, "bit.cast",
                                  "size of '__builtin_bit_cast' source type "
                                  "'{}' does not match destination type '{}' "
                                  "({} vs {} bytes)",
                                  from, to, from_layout->size, to_layout->size);
    if (!trivially_copyable(context, to))
        return context.ill_formed(at, "bit.cast",
                                  "'__builtin_bit_cast' destination type must "
                                  "be trivially copyable");
    if (!trivially_copyable(context, from))
        return context.ill_formed(at, "bit.cast",
                                  "'__builtin_bit_cast' source type must be "
                                  "trivially copyable");
    return Expression(new (context) BitCastNode(at, to, operand));
}

/* the designator is read as member accesses and subscripts of an object
   that is only declared, so that the members' names mean what they do
   anywhere else ([class.member.lookup], [class.access],
   [class.union.anon]) */
Analysed<Expression> ExpressionRules::offset_of(GnuOffsetofExpression written)
{
    Location at = context.location(written);
    Failures failures;
    Optional<Expression> designated;
    if (auto type = offsetof_type(written); !type)
        failures.add(type.failure());
    else
        designated = Expression(
            new (context) DeclaredValue(at, *type, ValueCategory::Lvalue));
    ScratchFrame<syntax::OffsetofStep> steps(context.scratch);
    syntax::offsetof_steps(written, steps);
    for (syntax::OffsetofStep step : steps) {
        /* after a failure no member can be looked up, but the indices are
           written expressions of their own */
        if (failures) {
            if (step.subscript)
                failures.add(expression(step.part));
            continue;
        }
        auto next = offsetof_step(*designated, step);
        if (!next)
            failures.add(next.failure());
        else
            designated = *next;
    }
    if (failures)
        return failures.failed();
    return offset_of(at, *designated);
}

/* [support.types.layout]: the class the designator is of */
Analysed<Type> ExpressionRules::offsetof_type(GnuOffsetofExpression written)
{
    Location at = context.location(written);
    auto type = DeclarationRules(context).only_type_id(written.type_id());
    if (!type || type->is_dependent())
        return type;
    auto c = type->as_class();
    if (!c)
        return context.ill_formed(at, "ext:gnu_offsetof",
                                  "offsetof requires struct, union, or "
                                  "class type, '{}' invalid",
                                  *type);
    if (Checked made = TemplateRules(context).complete(*type); !made)
        return made.failure();
    if (!type->is_complete()) {
        Failed failed = context.ill_formed(at, "ext:gnu_offsetof",
                                           "offsetof of incomplete type "
                                           "'{}'",
                                           *type);
        context.note(c->where(), "forward declaration of '{}'",
                     Declaration(*c));
        return failed;
    }
    return type;
}

/* one member access or subscript of the designator */
Analysed<Expression> ExpressionRules::offsetof_step(Expression designated,
                                                    syntax::OffsetofStep step)
{
    SyntaxElement part = step.part;
    if (step.subscript) {
        auto index = expression(part);
        if (!index)
            return index.failure();
        if (designated.is_type_dependent() || index->is_type_dependent())
            return Expression(*dependent_operation(
                part, DependentForm::Subscript, 0, designated, *index));
        if (!designated.type().as_array())
            return context.ill_formed(part, "ext:gnu_offsetof",
                                      "offsetof requires array type, "
                                      "'{}' invalid",
                                      designated.type());
        return subscript_values(context.location(part), designated, *index);
    }
    Location place = context.location(part);
    auto member = member_lookup(place, part, place, designated,
                                context.name(part), false);
    if (!member)
        return member.failure();
    return member_expression(*member);
}

/* the subobject's place: known bytes, and what the program computes, a
   subscript that is no constant times its element's size ([impl.clang]:
   the expression is then no constant) */
Analysed<Expression> ExpressionRules::offset_of(Location at,
                                                Expression designated)
{
    Type size = Type::fundamental(context.size_type());
    if (designated.is_value_dependent() ||
        designated.designated_object().type().is_instantiation_dependent())
        return Expression(new (context) OffsetOfNode(at, size, designated, 0));
    if (auto field = designated_bit_field(designated)) {
        Failed failed = context.ill_formed(
            at, "ext:gnu_offsetof", "cannot compute offset of bit-field '{}'",
            field->name());
        context.note(field->where(), "bit-field is declared here");
        return failed;
    }
    uint64_t offset = 0;
    Optional<Expression> computed;
    Expression e = designated;
    while (e.kind() != ExpressionKind::Assigned) {
        if (e.kind() == ExpressionKind::Member) {
            DataMember member = e.accessed_member();
            if (member.type().as_reference())
                return context.not_yet(at, "ext:gnu_offsetof",
                                       "offsetof of a member of reference "
                                       "type");
            offset += member.offset();
            e = e.object();
            continue;
        }
        if (e.kind() == ExpressionKind::Conversion &&
            e.conversion() == ConversionKind::DerivedToBase) {
            Class derived = *e.operand().type().as_class();
            Class::BaseSubobjects found =
                derived.find_base(*e.type().as_class());
            if (found.virtual_base)
                return context.ill_formed(
                    at, "ext:gnu_offsetof",
                    "invalid application of 'offsetof' to a field of a "
                    "virtual base");
            offset += found.first_offset;
            e = e.operand();
            continue;
        }
        /* E1[E2]: *((E1) + (E2)) of an array and an integer */
        bool subscript =
            e.kind() == ExpressionKind::Indirection &&
            e.operand().kind() == ExpressionKind::Binary &&
            e.operand().left().kind() == ExpressionKind::Conversion &&
            e.operand().left().conversion() == ConversionKind::ArrayToPointer;
        auto layout = context.layout(e.type());
        if (!subscript || !layout)
            return context.not_yet(at, "ext:gnu_offsetof",
                                   "offsetof of this subobject");
        Expression index = e.operand().right();
        e = e.operand().left().operand();
        auto known = ConstantExpressionRules(context).evaluate(
            index, ConstantExpressionRules::Report::Nothing);
        if (!known)
            return known.failure();
        if (*known) {
            offset += (**known).low * layout->size;
            continue;
        }
        Expression element = new (context)
            LiteralExpression(at, size, layout->size, LiteralCategory::Integer);
        auto scaled =
            binary_values(at, BinaryOperator::Multiply, index, element);
        if (scaled && computed)
            scaled = binary_values(at, BinaryOperator::Add, *computed, *scaled);
        if (!scaled)
            return scaled.failure();
        computed = *scaled;
    }
    Expression known = new (context) OffsetOfNode(at, size, designated, offset);
    if (!computed)
        return known;
    return binary_values(at, BinaryOperator::Add, known, *computed);
}

} // namespace cplusplus::sema2
