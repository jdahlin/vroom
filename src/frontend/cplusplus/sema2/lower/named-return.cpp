/*
 * named-return.cpp: [class.copy.elision]/1.1: the local variables that are
 * their function's result object.
 */
module;

#include <ranges>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

/* [class.copy.elision]/1.1: "in a return statement in a function with a class
   return type, when the expression is the name of a non-volatile object with
   automatic storage duration (other than a function parameter ...) with the
   same type (ignoring cv-qualification) as the function return type": the
   variable whose copy or move initializes the result */
Optional<Variable> Lowering::returned_variable(Expression operand) const
{
    Expression source = operand;
    if (operand.kind() == ExpressionKind::Construct) {
        if (operand.argument_count() != 1)
            return none_value;
        source = operand.argument(0);
    } else if (operand.kind() != ExpressionKind::LvalueToRvalue) {
        return none_value;
    } else {
        source = operand.operand();
    }
    /* (/3: a move of the variable first) */
    source = source.without_conversions();
    if (source.kind() != ExpressionKind::Name)
        return none_value;
    auto v = source.declaration()->as_variable();
    if (!v || v->binding() ||
        v->storage_duration() != StorageDuration::Automatic ||
        v->type().is_volatile() ||
        /* [ext:gnu_attributes]: its function is given its own object */
        v->symbol_attributes().cleanup ||
        !(context.unqualified(v->type()) ==
          context.unqualified(operand.type())))
        return none_value;
    return v;
}

bool Lowering::is_elided(Variable v) const
{
    bool found = false;
    for (Variable made : elided)
        found = found || made == v;
    return found;
}

/* two paths' returns together: of one variable only when both are */
void Lowering::Returns::join(const Returns &other)
{
    if (!other.any)
        return;
    if (any && !(variable == other.variable))
        variable = none_value;
    if (!any)
        variable = other.variable;
    any = true;
}

/* [impl.clang]: a variable is the result object when each return in its
   scope returns it (another's would overwrite it); what the returns in `s`
   return */
Lowering::Returns Lowering::find_elided_variables(Statement s)
{
    Returns returns;
    switch (s.kind()) {
    case StatementKind::Return:
        returns.any = true;
        if (auto operand = s.operand())
            returns.variable = returned_variable(*operand);
        return returns;
    case StatementKind::Compound: {
        OwnedArray<Statement> statements;
        for (Statement inner : s.statements())
            statements.append(inner);
        /* (from the end: a variable's scope is what follows it) */
        for (Statement inner : std::views::reverse(statements)) {
            if (inner.kind() == StatementKind::Declaration) {
                for (Variable v : inner.variables())
                    if (returns.variable && *returns.variable == v)
                        elided.append(v);
                continue;
            }
            returns.join(find_elided_variables(inner));
        }
        return returns;
    }
    case StatementKind::If:
        returns = find_elided_variables(s.then_statement());
        if (auto otherwise = s.else_statement())
            returns.join(find_elided_variables(*otherwise));
        return returns;
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::Switch:
        return find_elided_variables(s.body());
    case StatementKind::Case:
    case StatementKind::Label:
    case StatementKind::LocalLabel:
        return find_elided_variables(s.labeled());
    case StatementKind::Try:
        returns = find_elided_variables(s.body());
        for (Statement handler : s.handlers())
            returns.join(find_elided_variables(handler));
        return returns;
    case StatementKind::Handler:
        return find_elided_variables(s.body());
    case StatementKind::Declaration:
    case StatementKind::Expression:
    case StatementKind::Fallthrough:
    case StatementKind::Break:
    case StatementKind::Continue:
    case StatementKind::StaticAssert:
    case StatementKind::Goto:
    case StatementKind::ComputedGoto:
    case StatementKind::Assembly:
    case StatementKind::Assume:
    /* (a template's alone) */
    case StatementKind::RangeFor:
        return returns;
    }
    return returns;
}

} // namespace cplusplus::sema2

} // extern "C++"
