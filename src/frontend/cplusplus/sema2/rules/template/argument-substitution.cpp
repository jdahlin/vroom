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

Checked Substitution::arguments_valid(Type pattern)
{
    auto written = pattern.dependent_specialization();
    if (!written || context.is_trapping())
        return done;
    for (uint32_t i = 0; i < written->argument_count(); i++) {
        TemplateArgument one = written->argument(i);
        if (one.kind != TemplateArgumentKind::Expression || one.expansion)
            continue;
        auto to = type(context.bound_type(one.type));
        if (!to || !*to)
            continue;
        auto value = expression(context.expression(*one.dependent));
        if (!value)
            return value.failure();
        if (value->is_value_dependent())
            continue;
        auto converted =
            TemplateRules(context).non_type_argument(**to, *value, point);
        if (!converted)
            return converted.failure();
    }
    return done;
}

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
            /* ([temp.alias]/2: an alias's parameter may stand for T::template X
               of a T not known yet) */
            if (found->kind != TemplateArgumentKind::Template &&
                found->kind != TemplateArgumentKind::DependentTemplate)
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
    /* [temp.over.link]/5: enable_if<C> of an alias template's parameter C is
       equivalent to one of C's argument: this parameter converts it */
    if (named.kind() == ExpressionKind::TemplateParameterValue &&
        value->is_value_dependent())
        if (auto given = argument(named.template_parameter());
            given && given->kind == TemplateArgumentKind::Expression)
            value = context.expression(*given->dependent);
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

Optional<Specialization> TemplateRules::alias_as_written(Specialization named,
                                                         Location at)
{
    Template of = named.of();
    auto written = of.pattern()->as_type_alias()->as_dependent_specialization();
    if (!written)
        return none_value;
    Specialization pattern = context.specialization(*written);
    Substitution substitution(context, at, of.depth(), named);
    (void)enclose(of, substitution);
    ScratchFrame<TemplateArgument> made(context.scratch);
    for (TemplateArgument argument : pattern.arguments()) {
        /* (a parameter's name alone, parenthesized or not, is its argument) */
        if (argument.kind == TemplateArgumentKind::Expression &&
            !argument.expansion) {
            Expression e = context.expression(*argument.dependent);
            while (e.kind() == ExpressionKind::Conversion && !e.is_explicit())
                e = e.operand();
            if (e.kind() != ExpressionKind::TemplateParameterValue) {
                /* (not those of a type among the arguments) */
                Restore<bool> counts(substitution.keeps_pack_counts, true);
                auto value = substitution.expression(e);
                if (!value)
                    return none_value;
                made.append(TemplateArgument::of_expression(value->type(),
                                                            value->index()));
                continue;
            }
        }
        if (argument.expansion) {
            auto valid =
                substitution.expand(argument, made, ArgumentMatching::Matched);
            if (!valid || !*valid)
                return none_value;
            continue;
        }
        auto one = substitution.substituted_argument(argument,
                                                     ArgumentMatching::Matched);
        if (!one || !*one)
            return none_value;
        made.append(**one);
    }
    Type whole = Specializations(context).written(pattern.of(), made.span());
    return context.specialization(*whole.as_dependent_specialization());
}

bool TemplateRules::record_aliases(Type type, Location at)
{
    if (!type.is_dependent())
        return false;
    if (!type.as_array())
        type = type.unqualified();
    if (context.written_by_alias(type))
        return true;
    bool any = false;
    Optional<SpecializationIndex> template_id;
    if (auto made = type.as_transformation()) {
        if (made->which != TypeTransformation::AliasNamed)
            return false;
        any = true;
        if (auto id = alias_as_written(
                context.specialization(
                    *made->operand.as_dependent_specialization()),
                at))
            template_id = id->index();
    } else if (auto pointer = type.as_pointer()) {
        any = record_aliases(pointer->pointee(), at);
    } else if (auto reference = type.as_reference()) {
        any = record_aliases(reference->referred(), at);
    } else if (auto array = type.as_array()) {
        any = record_aliases(array->element(), at);
    } else if (auto member = type.as_member_pointer()) {
        any = record_aliases(member->class_type(), at);
        any = record_aliases(member->member_type(), at) || any;
    } else if (auto function = type.as_function_type()) {
        any = record_aliases(function->return_type(), at);
        for (Type parameter : function->parameter_types())
            any = record_aliases(parameter, at) || any;
    } else if (auto listed = type.as_dependent_specialization()) {
        for (TemplateArgument argument :
             context.specialization(*listed).arguments())
            if (argument.kind == TemplateArgumentKind::Type)
                any = record_aliases(context.bound_type(argument.type), at) ||
                      any;
        template_id = listed;
    }
    if (!any)
        return false;
    auto plain = Substitution(context, at).type(type);
    if (!plain || !*plain)
        return false;
    context.types_by_alias.append({.written = type.stored(),
                                   .plain = (*plain)->stored(),
                                   .template_id = template_id});
    return true;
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
    bool rearranged = false;
    /* ([temp.arg.template]/3: T::template X, the template it names now
       matched with its parameter) */
    for (uint32_t i = from; i < of.argument_count(); i++)
        rearranged =
            rearranged || of.argument(i).expansion ||
            of.argument(i).kind == TemplateArgumentKind::DependentTemplate;
    auto valid = each_argument(of, from, ArgumentMatching::Matched, made);
    if (!valid || !*valid)
        return valid;
    /* (a builtin template has no parameters to arrange them among) */
    if ((!rearranged && !named) ||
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
