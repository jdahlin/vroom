/*
 * expression-statement.cpp: [stmt.expr] Expression statement.
 *
 *     expression-statement:
 *         expression_opt ;
 */
#include "../template/unexpanded-packs.h"
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../basic/qualified-lookup.h"
#include "../../syntax/packs.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/overloaded-address.h"

namespace cplusplus::sema2
{

/* [stmt.expr]/1: "The expression is a discarded-value expression"; "An
   expression statement with the expression missing is called a null
   statement." */
Analysed<Statement>
StatementRules::expression_statement(ExpressionStatement written)
{
    Location at = context.location(written);
    SyntaxElement operand = syntax::expression_statement_operand(written);
    if (!operand)
        return new (context) ExpressionStatementNode(at, none_value);
    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto value = expressions.expression(operand);
    if (!value)
        return value.failure();
    return discarded_value(at, *value, binaries);
}

/* ... of the operand `written`, analysed after `binaries` binary operators */
Analysed<Statement> StatementRules::discarded_value(Location at,
                                                    Expression written,
                                                    uint32_t binaries)
{
    ExpressionRules expressions(context);
    Analysed<Expression> value = written;
    if (Checked used = expressions.not_member_function(*value); !used)
        return used.failure();
    if (Checked checked =
            expanded(context, *value, value->where(), "expression");
        !checked)
        return checked.failure();
    /* [over.over]/1: a set of overloaded functions without a target */
    if (value->kind() == ExpressionKind::OverloadSet &&
        !value->is_type_dependent()) {
        value = OverloadedAddress(context).without_target(*value);
        if (!value)
            return value.failure();
    }
    auto discarded = expressions.discarded(*value);
    if (!discarded)
        return discarded.failure();
    if (context.binary_count() != binaries) {
        InitializationRules(context).check_full_expression(*value);
        unused_result(*value);
    }
    return new (context) ExpressionStatementNode(at, *discarded);
}

/* [impl.clang] -Wunused-comparison: a comparison's result discarded,
   reported with its statement (the other operators' results are
   -Wunused-value's, reported with their block: unused_values) */
void StatementRules::unused_result(Expression discarded)
{
    if (discarded.kind() != ExpressionKind::Binary)
        return;
    switch (discarded.binary_operator()) {
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        context.warning(discarded.where(), "unused-comparison",
                        "equality comparison result unused");
        return;
    case BinaryOperator::Less:
    case BinaryOperator::Greater:
    case BinaryOperator::LessEqual:
    case BinaryOperator::GreaterEqual:
        context.warning(discarded.where(), "unused-comparison",
                        "relational comparison result unused");
        return;
    default:
        return;
    }
}

/* [impl.clang] -Wunused-value: an expression statement whose operator's
   result is discarded, at the end of its block as clang reports it */
void StatementRules::unused_values(const ScratchFrame<Statement> &statements)
{
    for (Statement s : statements) {
        if (s.kind() != StatementKind::Expression || !s.operand())
            continue;
        Expression e = *s.operand();
        bool compares = e.kind() == ExpressionKind::Binary &&
                        e.binary_operator() >= BinaryOperator::Less &&
                        e.binary_operator() <= BinaryOperator::NotEqual;
        if ((e.kind() == ExpressionKind::Binary && !compares) ||
            e.kind() == ExpressionKind::Unary)
            context.warning(e.where(), "unused-value",
                            "expression result unused");
    }
}

/* C::v, of a static data member or an enumerator */
Analysed<Expression> StatementRules::member_value(QualifiedRegion region,
                                                  SyntaxElement identifier)
{
    auto found = QualifiedNameRules(context).lookup(
        region, context.name(identifier), identifier);
    if (!found)
        return found.failure();
    if (found->empty())
        return not_found_in(context, identifier, region, "member");
    ExpressionRules expressions(context);
    if (region.kind() == QualifiedRegion::Kind::Class)
        if (Checked checked = expressions.qualified_member_access(
                context.location(identifier), *found,
                *region.owner()->as_class());
            !checked)
            return checked.failure();
    return expressions.named_entity(identifier, *found, {.levels = 1});
}

/* [temp.names]/3: "the first non-nested > is taken as the ending delimiter":
   the simple-declaration T<C::v<1>::m> a; whose C::v is a value is the
   expression T<(C::v < 1)>::m > a (none: it is a declaration) */
Analysed<Optional<Statement>>
StatementRules::comparison_statement(syntax::SimpleDeclaration written)
{
    using Result = Optional<Statement>;
    DeclSpecifierSeq specifiers = written.decl_specifier_seq();
    SyntaxElement right = written.identifier();
    if (!specifiers || !right || specifiers.elements().size() != 1)
        return Result();
    SyntaxElement type = specifiers.elements()[0];
    if (type.is_token())
        return Result();
    syntax::QualifiedName named;
    if (SimpleTemplateId::accepts(type.kind()))
        named.template_id = SimpleTemplateId(type);
    else if (SimpleTypeName::accepts(type.kind()))
        named = syntax::qualified_name(type);
    if (!named.template_id)
        return Result();
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(named.template_id.template_id().arguments(),
                            &items);
    if (items.size() != 1 || items[0].is_token() ||
        !QualifiedId::accepts(items[0].kind()))
        return Result();
    auto [nested, member, nested_id] = syntax::qualified_name(items[0]);
    if (!nested || !member.is_identifier())
        return Result();
    auto compared = compared_member(context, NestedNameSpecifier(nested));
    if (!compared)
        return compared.failure();
    if (!*compared)
        return Result();
    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto argument = expressions.binary_operation(
        member_value((*compared)->region, (*compared)->identifier),
        {.left = {},
         .op = (*compared)->less,
         .right = (*compared)->right,
         .kind = SyntaxKind::RelationalExpression});
    if (!argument)
        return argument.failure();
    SyntaxElement name = named.template_id.template_id().name();
    Optional<QualifiedRegion> region;
    if (named.nested) {
        auto within = qualifier(context, NestedNameSpecifier(named.nested));
        if (!within)
            return within.failure();
        region = within->region;
    }
    Analysed<LookupResult> found = Failed{Failure::Diagnosed};
    if (region)
        found = QualifiedNameRules(context).lookup(*region, context.name(name),
                                                   name);
    else
        found = NameLookup(context).unqualified(context.name(name), name);
    if (!found)
        return found.failure();
    Optional<Template> of;
    if (auto first = found->first())
        of = injected_template(*first);
    if (!of || of->templated() != DeclarationKind::Class ||
        of->parameter_count() != 1 || of->parameter(0).pack ||
        of->parameter(0).kind != TemplateParameterKind::NonType)
        return context.not_yet(written, "temp.names",
                               "a comparison as the argument of this template");
    TemplateRules templates(context);
    Location at = context.location(items[0]);
    auto parameter = templates.parameter_type(*of, 0, {}, at);
    if (!parameter)
        return parameter.failure();
    if (!*parameter || argument->is_type_dependent() ||
        argument->is_value_dependent())
        return context.not_yet(written, "temp.names",
                               "a dependent comparison as a template argument");
    auto given = templates.non_type_argument(**parameter, *argument, at);
    if (!given)
        return given.failure();
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    arguments.append(*given);
    auto made = templates.class_specialization(*of, arguments.span(), at);
    if (!made)
        return made.failure();
    if (Checked complete = templates.complete(*made); !complete)
        return complete.failure();
    auto value = expressions.binary_operation(
        member_value(QualifiedRegion::of_class(*made), member),
        {.left = {},
         .op = (*compared)->greater,
         .right = right,
         .kind = SyntaxKind::RelationalExpression});
    if (!value)
        return value.failure();
    auto statement =
        discarded_value(context.location(written), *value, binaries);
    if (!statement)
        return statement.failure();
    return Result(*statement);
}

} // namespace cplusplus::sema2
