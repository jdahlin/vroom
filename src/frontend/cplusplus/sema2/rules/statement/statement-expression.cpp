/*
 * statement-expression.cpp: [ext:gnu_statement_expressions] a
 * compound-statement in parentheses as an expression, and
 * [ext:gnu_labels_as_values] a label's address.
 */
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

Analysed<Expression>
StatementRules::statement_expression(ParenthesizedOrThis written)
{
    Location at = context.location(written);
    /* (in a function: its block's) */
    Optional<Scope> region = context.scope();
    while (region && region->kind() != ScopeKind::FunctionParameters &&
           region->kind() != ScopeKind::Namespace)
        region = region->enclosing();
    if (context.within.in_default_argument && !context.active_lambda())
        return context.ill_formed(at, "ext:gnu_statement_expressions",
                                  "default argument may not use a GNU "
                                  "statement expression");
    if (!region || region->kind() == ScopeKind::Namespace)
        return context.ill_formed(at, "ext:gnu_statement_expressions",
                                  "statement expression not allowed at file "
                                  "scope");
    BlockScope block(context);
    context.restrict_entry(ScopeEntry::StatementExpression);
    auto body =
        compound_statement(syntax::statement_expression_body(written), true);
    if (!body)
        return body.failure();
    return block_expression(at, *body);
}

Expression StatementRules::block_expression(Location at, Statement block,
                                            bool dependent)
{
    Type type = Type::fundamental(FundamentalType::Void);
    Optional<Statement> last;
    for (Statement s : block.statements())
        last = s;
    if (last && last->kind() == StatementKind::Expression && last->operand() &&
        (last->operand()->is_prvalue() || last->operand()->is_type_dependent()))
        type = last->operand()->type();
    return new (context) StatementExpressionNode(at, block, type, dependent);
}

/* GCC manual 6.1: "The last thing in the compound statement should be an
   expression followed by a semicolon; the value of this subexpression
   serves as the value of the entire construct."  [impl.clang]: a prvalue,
   an object of class type copied or moved */
Analysed<Statement> StatementRules::value_statement(ExpressionStatement written)
{
    auto last = ExpressionRules(context).expression(
        syntax::expression_statement_operand(written));
    if (!last)
        return last.failure();
    auto value = block_value(*last);
    if (!value)
        return value.failure();
    InitializationRules(context).check_full_expression(*value);
    return new (context)
        ExpressionStatementNode(context.location(written), *value);
}

Analysed<Expression> StatementRules::block_value(Expression last)
{
    if (last.is_type_dependent() || last.type().is_void())
        return last;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = {},
                  .place = last.where()});
    if (last.type().as_class())
        return initialization.copy_initialize(last.type().unqualified(), last);
    return initialization.pointer_value(last);
}

Analysed<Expression> StatementRules::label_address(GnuLabelAddress written)
{
    SyntaxElement identifier = syntax::addressed_label(written);
    return address_of_label(context.location(written),
                            context.name(identifier));
}

Expression StatementRules::address_of_label(Location at, Name name)
{
    context.label_addresses.append(at);
    return new (context) LabelAddressNode(
        at, label_named(name, at, true),
        context.pointer_to(Type::fundamental(FundamentalType::Void)));
}

} // namespace cplusplus::sema2
