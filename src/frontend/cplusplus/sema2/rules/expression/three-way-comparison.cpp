/*
 * three-way-comparison.cpp: [expr.spaceship] Three-way comparison operator,
 * the built-in one:
 *
 *     compare-expression:
 *         shift-expression
 *         compare-expression <=> shift-expression
 *
 * and the comparison category types ([cmp.categories]) it yields.  The
 * value is a BinaryExpression of a signed integer type, whose
 * representation the category's object has (a BitCastNode of it): the
 * library's less, equal and greater are -1, 0 and 1, and its unordered is
 * kept in the operation.
 */
module;

#include <array>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_expression;
import :context;
import :model;
import :rules_basic;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

const char *category_spelling(ComparisonCategory category)
{
    switch (category) {
    case ComparisonCategory::Partial:
        return "partial_ordering";
    case ComparisonCategory::Weak:
        return "weak_ordering";
    case ComparisonCategory::Strong:
        return "strong_ordering";
    }
    VBUG("a comparison category of no name");
}

/* a function, or a pointer to one: <=> orders objects */
bool is_function_operand(Type type)
{
    if (auto pointer = type.as_pointer())
        return pointer->pointee().as_function_type().has_value();
    return type.as_function_type().has_value();
}

bool mixes_enumeration(Type enumeration, Type other)
{
    if (!enumeration.is_enumeration())
        return false;
    return other.is_floating_point() ||
           (other.is_enumeration() &&
            !(other.unqualified() == enumeration.unqualified()));
}

bool is_bool(Type type)
{
    return !type.as_array() &&
           type.unqualified() == Type::fundamental(FundamentalType::Bool);
}

static constexpr std::array categories{ComparisonCategory::Partial,
                                       ComparisonCategory::Weak,
                                       ComparisonCategory::Strong};

} // namespace

Optional<Class> ComparisonCategoryRules::type(ComparisonCategory category)
{
    ReachableNames reachable(context);
    auto std_ = context.global_scope().find(context.library_names().std_);
    if (!std_ || !std_->as_namespace())
        return none_value;
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_namespace(*std_->as_namespace()),
        context.name_of(category_spelling(category)), SyntaxElement());
    if (!found || found->empty())
        return none_value;
    return found->first()->as_class();
}

Analysed<Class> ComparisonCategoryRules::needed(Location at,
                                                ComparisonCategory category)
{
    auto c = type(category);
    /* /8: "If a <=> expression is used ... before the header <compare> is
       included, the program is ill-formed" */
    if (!c)
        return context.ill_formed(
            at, "expr.spaceship",
            "cannot use builtin operator '<=>' because type 'std::{}' was "
            "not found; include <compare>",
            category_spelling(category));
    return *c;
}

Optional<ComparisonCategory> ComparisonCategoryRules::of(Type type)
{
    auto c = type.as_class();
    if (!c)
        return none_value;
    for (ComparisonCategory category : categories)
        if (c->name() == context.name_of(category_spelling(category)))
            if (auto known = this->type(category); known && *known == *c)
                return category;
    return none_value;
}

Analysed<Expression> ComparisonCategoryRules::value(Location at, Class c,
                                                    const char *name)
{
    auto found = c.members().find(context.name_of(name));
    Optional<Variable> member;
    if (found)
        member = found->as_variable();
    if (!member || member->type().as_array() ||
        !(member->type().unqualified() == Type::of_class(c)))
        return context.ill_formed(at, "expr.spaceship",
                                  "standard library implementation of '{}' is "
                                  "not supported; member '{}' does not have "
                                  "expected form",
                                  c, name);
    return new (context) VariableName(at, *member);
}

Optional<Type> ComparisonCategoryRules::representation(Class c)
{
    auto layout = context.layout(Type::of_class(c));
    if (!layout)
        return none_value;
    for (FundamentalType t : {FundamentalType::SignedChar,
                              FundamentalType::ShortInt, FundamentalType::Int})
        if (context.layout(Type::fundamental(t))->size == layout->size)
            return Type::fundamental(t);
    return none_value;
}

Analysed<int64_t> ComparisonCategoryRules::represented(Location at, Class c,
                                                       const char *name)
{
    auto type = representation(c);
    auto member = value(at, c, name);
    if (!member)
        return member.failure();
    Optional<uint64_t> bits;
    if (type) {
        auto evaluated = ConstantExpressionRules(context).evaluate(
            new (context) BitCastNode(at, *type, *member),
            ConstantExpressionRules::Report::Nothing);
        if (!evaluated)
            return evaluated.failure();
        if (*evaluated)
            bits = (**evaluated).low;
    }
    if (!bits)
        return context.not_yet(at, "expr.spaceship",
                               "a comparison category of another "
                               "representation than an integer");
    return static_cast<int64_t>(*bits);
}

Analysed<Expression> ExpressionRules::three_way(Location at, Expression left,
                                                Expression right)
{
    /* (/6 converts an array to a pointer when the other operand is a
       pointer) */
    if (left.type().as_array() && right.type().as_array())
        return invalid_operands(at, left, right);
    /* /3: "If one of the operands is of type bool and the other is not,
       the program is ill-formed." */
    if (is_bool(left.type()) != is_bool(right.type()))
        return invalid_operands(at, left, right);
    /* /7: "the usual arithmetic conversions ... enumeration or a pointer";
       no function has an order */
    if (is_function_operand(left.type()) || is_function_operand(right.type()))
        return invalid_operands(at, left, right);
    /* [impl.clang]: nor has an enumeration one with a floating-point value
       or with another enumeration's */
    if (mixes_enumeration(left.type(), right.type()) ||
        mixes_enumeration(right.type(), left.type()))
        return invalid_operands(at, left, right);
    /* the operands converted as < converts them, whose rules are <=>'s
       but for the narrowing and the result (/4: "the usual arithmetic
       conversions are applied to the operands"; /5, /6: an enumeration's
       or a pointer's) */
    auto less = built_in_binary(at, BinaryOperator::Less, left, right);
    if (!less)
        return less.failure();
    if (less->kind() != ExpressionKind::Binary)
        return context.not_yet(at, "expr.spaceship",
                               "the built-in <=> of these operands");
    Expression l = less->left();
    Expression r = less->right();
    Type operand = l.type().unqualified();
    /* /4: "If a narrowing conversion ([dcl.init.list]) is required, other
       than from an integral type to a floating-point type, the program is
       ill-formed": after the promotions, of one signedness to the other,
       unless a constant keeps its value (/5: two operands of one
       enumeration are converted to its underlying type) */
    bool one_enumeration =
        left.type().is_enumeration() &&
        left.type().unqualified() == right.type().unqualified();
    if (operand.is_integral() && !one_enumeration)
        for (Expression from : {left, right}) {
            Type source = from.type().unqualified();
            if (!source.is_arithmetic() && !source.is_enumeration())
                continue;
            FundamentalType given = source.representation();
            bool given_signed = context.is_signed(given);
            bool taken_signed = context.is_signed(operand.representation());
            uint64_t size = context.layout(source)->size;
            if (given_signed == taken_signed ||
                size < context.layout(Type::fundamental(FundamentalType::Int))
                           ->size ||
                (!given_signed && size < context.layout(operand)->size))
                continue;
            auto constant = ConstantExpressionRules(context).evaluate(
                from, ConstantExpressionRules::Report::Nothing);
            if (constant && *constant) {
                /* (a constant the conversion does not change) */
                FundamentalType taken = operand.representation();
                ConstantValue made =
                    context.converted_value(**constant, given, taken).value;
                if (context.same_number(**constant, given, made, taken))
                    continue;
            }
            return context.ill_formed(from.where(), "expr.spaceship",
                                      "argument to 'operator<=>' cannot be "
                                      "narrowed from type '{}' to '{}'",
                                      source, operand);
        }
    /* /4.2, /4.3, /6: "of type std::strong_ordering" of integral operands
       and pointers, "std::partial_ordering" of floating-point ones */
    ComparisonCategory category = ComparisonCategory::Strong;
    if (operand.is_floating_point())
        category = ComparisonCategory::Partial;
    ComparisonCategoryRules rules(context);
    auto result = rules.needed(at, category);
    if (!result)
        return result.failure();
    Type type = Type::of_class(*result);
    if (Checked made = TemplateRules(context).complete(type); !made)
        return made.failure();
    const char *equal = "equal";
    int64_t unordered = 0;
    if (category == ComparisonCategory::Partial) {
        equal = "equivalent";
        auto value = rules.represented(at, *result, "unordered");
        if (!value)
            return value.failure();
        unordered = *value;
    }
    auto value_less = rules.represented(at, *result, "less");
    if (!value_less)
        return value_less.failure();
    auto value_equal = rules.represented(at, *result, equal);
    if (!value_equal)
        return value_equal.failure();
    auto value_greater = rules.represented(at, *result, "greater");
    if (!value_greater)
        return value_greater.failure();
    if (*value_less != -1 || *value_equal != 0 || *value_greater != 1 ||
        unordered != static_cast<int8_t>(unordered))
        return context.not_yet(at, "expr.spaceship",
                               "a comparison category whose values are not "
                               "-1, 0 and 1");
    Expression number =
        new (context) BinaryExpression(at, l, r, *rules.representation(*result),
                                       static_cast<int8_t>(unordered));
    return new (context) BitCastNode(at, type, number);
}

} // namespace cplusplus::sema2

} // extern "C++"
