/*
 * constraint-explanation.cpp: [impl.clang] why a constraint is not satisfied,
 * in the notes to the error that says so: the first atomic constraint or
 * requirement that decides, with the arguments ([temp.constr.op]/2, /3).
 *
 * Nothing is kept while constraints are checked: the one that failed is
 * checked again here, a step at a time.
 */
#include "../basic/written-type.h"
#include "../class/access.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/overloaded-address.h"
#include "../../context/expression-printer.h"
#include "../../context/specializations.h"
#include "constraint-order.h"
#include "templates.h"

namespace cplusplus::sema2
{

Specialization
TemplateRules::concept_id(Template concept_,
                          CheckedSpan<const TemplateArgument> arguments)
{
    return context.specialization(*Specializations(context)
                                       .written(concept_, arguments)
                                       .as_dependent_specialization());
}

/* the value of a concept-id, which keeps what it asked while an error may say
   so */
Expression
TemplateRules::concept_value(Location at, Satisfaction found, Template concept_,
                             CheckedSpan<const TemplateArgument> arguments)
{
    Expression value = context.satisfaction_value(at, found);
    if (!context.is_trapping() || !holds(found))
        context.concept_values.append(
            {.value = value.index(),
             .asked = concept_id(concept_, arguments).index()});
    return value;
}

Optional<Specialization> TemplateRules::unmet_concept(Expression value) const
{
    if (value.kind() != ExpressionKind::Literal ||
        !(value.value() == ConstantValue{}))
        return none_value;
    if (auto asked = context.concept_id_of(value))
        return context.specialization(*asked);
    return none_value;
}

/* "because 'X' does not satisfy 'C'" of a concept of one argument, else
   "because 'C<X, Y>' evaluated to false", and why */
void TemplateRules::explain_concept(Specialization asked, Location at,
                                    const char *because,
                                    std::string_view written)
{
    Template concept_ = asked.of();
    Optional<Declaration> pattern = concept_.pattern();
    if (!pattern || !pattern->as_variable() ||
        !pattern->as_variable()->initializer())
        return;
    if (asked.argument_count() == 1 &&
        asked.argument(0).kind != TemplateArgumentKind::Pack) {
        DiagnosticText argument;
        context.append_template_argument(argument, asked, 0);
        context.note(at, "{} '{}' does not satisfy '{}'", because,
                     argument.text(), concept_.name());
    } else {
        DiagnosticText shown;
        shown.append(written.data(), written.size());
        if (shown.empty()) {
            context.append_name(shown, concept_.name());
            context.append_template_arguments(shown, asked);
        }
        context.note(at, "{} '{}' evaluated to false", because, shown.text());
    }
    explain_constraint(*pattern->as_variable()->initializer(), concept_, asked);
}

void TemplateRules::explain_constraint(Expression constraint, Template of,
                                       Specialization arguments)
{
    /* (one that asks for itself was refused before) */
    if (context.constraint_depth > context.template_depth())
        return;
    Deeper deeper(context.constraint_depth);
    Substitution substitution(context, constraint.where(), of.depth(),
                              arguments);
    (void)enclose(of, substitution);
    substitution.explained_with = arguments;
    substitution.explain(constraint, "because");
}

/* " (1 > 4)": the values a false comparison of integers compared */
void TemplateRules::append_compared(DiagnosticText &out, Expression e)
{
    e = written_expression(e);
    if (e.kind() != ExpressionKind::Binary || !e.left().type().is_integral() ||
        !e.right().type().is_integral())
        return;
    switch (e.binary_operator()) {
    case BinaryOperator::Less:
    case BinaryOperator::Greater:
    case BinaryOperator::LessEqual:
    case BinaryOperator::GreaterEqual:
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        break;
    default:
        return;
    }
    InitializationRules initialization(context);
    auto left = initialization.constant_value(e.left());
    auto right = initialization.constant_value(e.right());
    if (!left || !right || !*left || !*right)
        return;
    out.append(" (");
    ExpressionPrinter(context, out)
        .operation(**left, e.left().type(), e.binary_operator(), **right,
                   e.right().type());
    out.append(")");
}

void Substitution::written_id(DiagnosticText &out, Expression id,
                              Optional<Type> first)
{
    DiagnosticText list;
    if (!explained_with || !WrittenType::arguments_within(
                               context, id.where(), *explained_with, list))
        return;
    Specialization named = context.specialization(id.written_variable());
    context.append_name(out, named.of().name());
    if (!first) {
        out.append(list);
        return;
    }
    context.format(out, "<{}, ", *first);
    out.append(list.text() + 1, list.size() - 1);
}

void Substitution::explain(Expression constraint, const char *because)
{
    ImmediateAccess immediate(context);
    if (auto parts = connective(constraint)) {
        auto first = satisfied(parts->left);
        if (!first)
            return;
        if (!holds(*first))
            explain(parts->left, because);
        if (!holds(*first) && parts->and_)
            return;
        const char *also = "and";
        if (parts->and_)
            also = because;
        explain(parts->right, also);
        return;
    }
    if (constraint.kind() == ExpressionKind::Requires) {
        Restore<bool> explains(explains_requirements, true);
        (void)requirements(constraint);
        return;
    }
    Diagnostics::Trapped why(context);
    if (constraint.kind() == ExpressionKind::VariableTemplateId &&
        context.specialization(constraint.written_variable())
            .of()
            .is_concept()) {
        ScratchFrame<TemplateArgument> made(context.scratch);
        Analysed<bool> valid = false;
        {
            Diagnostics::Trap trap(context);
            valid = substituted_complete_arguments(
                constraint.written_variable(), made);
            trap.answered();
        }
        if (valid && *valid) {
            Template of =
                context.specialization(constraint.written_variable()).of();
            if (Checked found = member_specialization(of); !found)
                return;
            if (auto mapped = declaration(of)->as_template())
                of = *mapped;
            DiagnosticText written;
            written_id(written, constraint, none_value);
            TemplateRules(context).explain_concept(
                TemplateRules(context).concept_id(of, made.span()),
                context.qualified_start(constraint.where()), because,
                {written.text(), written.size()});
            return;
        }
    } else {
        auto substituted = trapped(constraint);
        if (!substituted)
            return;
        if (*substituted) {
            Expression failed = written_expression(**substituted);
            /* (a fold-expression's operands) */
            while (auto parts = connective(failed)) {
                auto left =
                    InitializationRules(context).constant_value(parts->left);
                if (!left || !*left || !parts->and_)
                    break;
                failed = parts->right;
                if (**left == ConstantValue{})
                    failed = parts->left;
                failed = written_expression(failed);
            }
            if (auto asked = TemplateRules(context).unmet_concept(failed)) {
                TemplateRules(context).explain_concept(*asked, failed.where(),
                                                       because);
                return;
            }
            /* (a requires-expression in it has no more to say) */
            if (failed.kind() == ExpressionKind::Literal &&
                constraint.kind() != ExpressionKind::Literal)
                return;
            DiagnosticText shown;
            shown.append("'");
            size_t before = shown.size();
            Expression named = written_expression(constraint);
            if (named.kind() == ExpressionKind::LvalueToRvalue)
                named = named.operand();
            if (named.kind() == ExpressionKind::VariableTemplateId)
                written_id(shown, named, none_value);
            if (shown.size() == before)
                ExpressionPrinter(context, shown).print_written(failed, 99);
            shown.append("'");
            TemplateRules(context).append_compared(shown, failed);
            context.note(beginning(constraint), "{} {} evaluated to false",
                         because, shown.text());
            return;
        }
    }
    explain_type(constraint.where(), why);
    if (why.at())
        context.note(*why.at(),
                     "{} substituted constraint expression is ill-formed: {}",
                     because, why.text());
}

/* a type invalid with the arguments is no error yet: into `why` what it
   would be */
void Substitution::explain_type(Location at, const Diagnostics::Trapped &why)
{
    if (why.at())
        return;
    Diagnostics::Trap trap(context);
    (void)invalid_type(context, at, "temp.inst",
                       "a type invalid with the template's arguments");
    trap.answered();
}

/* ... the requirement `pattern`, invalid with these arguments by `why` */
void Substitution::explain_requirement(Expression pattern,
                                       const Diagnostics::Trapped &why)
{
    if (!explains_requirements)
        return;
    explain_type(pattern.where(), why);
    if (!why.at())
        return;
    DiagnosticText written;
    (void)context.written_requirement(pattern.where(), written);
    context.note(*why.at(), "because '{}' would be invalid: {}", written.text(),
                 why.text());
}

} // namespace cplusplus::sema2
