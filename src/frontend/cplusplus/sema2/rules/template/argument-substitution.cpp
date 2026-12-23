/*
 * argument-substitution.cpp: [temp.arg] the template arguments a pattern
 * writes, substituted: each converted to its parameter's type, or kept as
 * written for candidates that are not known yet (ArgumentMatching), and a
 * complete list arranged among its template's parameters.
 */
#include "../../context/specializations.h"
#include "class-deduction.h"
#include "templates.h"
#include "../expression/lambda.h"
#include "../basic/qualified-lookup.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"

namespace cplusplus::sema2
{

/* [temp.arg]: one template-argument substituted (none: invalid,
   [temp.deduct]/8) */
Substituted<TemplateArgument>
Substitution::substituted_argument(TemplateArgument written,
                                   ArgumentMatching matching)
{
    using Result = Optional<TemplateArgument>;
    switch (written.kind) {
    case TemplateArgumentKind::Value: {
        /* (of the current instantiation's enumeration) */
        auto of = type(context.bound_type(written.type));
        if (!of)
            return of.failure();
        if (!*of)
            return Result();
        return Result(context.value_argument(**of, context.value_of(written)));
    }
    case TemplateArgumentKind::Type: {
        auto substituted = type(context.bound_type(written.type));
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return Result();
        return Result(TemplateArgument::of_type(**substituted));
    }
    case TemplateArgumentKind::DependentTemplate: {
        auto substituted = written_name(context.bound_type(written.type));
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return Result();
        return dependent_template(**substituted, written.expansion);
    }
    case TemplateArgumentKind::Template: {
        Template named = context.named_template(written);
        if (auto position = named.parameter_position()) {
            auto found = argument(*position);
            if (!found)
                return Result(written);
            if (found->kind != TemplateArgumentKind::Template)
                return Result();
            TemplateArgument alone = *found;
            alone.expansion = false;
            return Result(alone);
        }
        return Result(TemplateArgument::of_template(
            declaration(named)->as_template()->index()));
    }
    case TemplateArgumentKind::Pack: {
        ScratchFrame<TemplateArgument> elements(context.scratch);
        for (TemplateArgument one : context.elements(written).arguments()) {
            if (one.expansion) {
                auto valid = expand(one, elements, matching);
                if (!valid)
                    return valid.failure();
                if (!*valid)
                    return Result();
                continue;
            }
            auto substituted = substituted_argument(one, matching);
            if (!substituted)
                return substituted.failure();
            if (!*substituted)
                return Result();
            elements.append(**substituted);
        }
        return Result(Specializations(context).pack(elements.span()));
    }
    case TemplateArgumentKind::Expression:
        break;
    }
    /* an argument of a dependent name, whose parameter is not known yet:
       converted when the arguments are matched */
    if (matching == ArgumentMatching::AwaitingCandidate) {
        auto value = expression(context.expression(*written.dependent));
        if (!value)
            return value.failure();
        return Result(
            TemplateArgument::of_expression(value->type(), value->index()));
    }
    auto substituted = type(context.bound_type(written.type));
    if (!substituted)
        return substituted.failure();
    if (!*substituted)
        return Result();
    Expression named = context.expression(*written.dependent);
    /* (decltype(auto) of a parameter's name is its argument's type) */
    if (named.kind() == ExpressionKind::TemplateParameterValue &&
        !named.parentheses() && (*substituted)->is_decltype_auto())
        if (auto given = argument(named.template_parameter());
            given && given->kind == TemplateArgumentKind::Value)
            return Result(*given);
    Diagnostics::Trap trap(context);
    auto value = expression(named);
    if (!value && value.failure().why == Failure::Diagnosed && trap.sprung())
        return Result();
    if (!value)
        return value.failure();
    if (value->is_type_dependent() || value->is_value_dependent() ||
        ClassDeduction::at_instantiation(**substituted))
        return Result(
            TemplateArgument::of_expression(**substituted, value->index()));
    auto constant = TemplateRules(context).non_type_argument(
        **substituted, *value, value->where());
    if (!constant && constant.failure().why == Failure::Diagnosed &&
        trap.sprung())
        return Result();
    if (!constant)
        return constant.failure();
    return Result(*constant);
}

Analysed<bool> Substitution::each_argument(Specialization of, uint32_t from,
                                           ArgumentMatching matching,
                                           ScratchFrame<TemplateArgument> &made)
{
    /* (each read by position: a specialization made below appends to
       their table) */
    for (uint32_t i = from; i < of.argument_count(); i++) {
        TemplateArgument argument = of.argument(i);
        if (argument.expansion) {
            auto valid = expand(argument, made, matching);
            if (!valid || !*valid)
                return valid;
            continue;
        }
        auto substituted = substituted_argument(argument, matching);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return false;
        made.append(**substituted);
    }
    return true;
}

Analysed<bool> Substitution::substituted_written_arguments(
    SpecializationIndex written, ScratchFrame<TemplateArgument> &made)
{
    return each_argument(context.specialization(written), 0,
                         ArgumentMatching::AwaitingCandidate, made);
}

Analysed<bool>
Substitution::substituted_matched_prefix(SpecializationIndex written,
                                         ScratchFrame<TemplateArgument> &made)
{
    return each_argument(context.specialization(written), 0,
                         ArgumentMatching::Matched, made);
}

/* [temp.dep.type]/9.6: a dependent simple-template-id's arguments,
   substituted (none: one invalid, [temp.deduct]/8) */
Analysed<bool> Substitution::substituted_complete_arguments(
    SpecializationIndex written, ScratchFrame<TemplateArgument> &made,
    uint32_t from, Optional<Template> named)
{
    Specialization of = context.specialization(written);
    bool expanded = false;
    for (uint32_t i = from; i < of.argument_count(); i++)
        expanded = expanded || of.argument(i).expansion;
    auto valid = each_argument(of, from, ArgumentMatching::Matched, made);
    if (!valid || !*valid)
        return valid;
    /* (a builtin template has no parameters to arrange them among) */
    if ((!expanded && !named) ||
        context.builtin_template_of(named.value_or(of.of())))
        return true;
    Template among = named.value_or(of.of());
    /* [temp.dep.type]/1: the defaults of a member template of the current
       instantiation are the specialization's */
    if (!named && !among.parameter_position()) {
        if (Checked found = member_specialization(among); !found)
            return found.failure();
        if (auto mapped = declaration(among)->as_template())
            among = *mapped;
    }
    return TemplateRules(context).arranged(among, made, point);
}

} // namespace cplusplus::sema2
