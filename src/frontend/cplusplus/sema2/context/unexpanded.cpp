/*
 * unexpanded.cpp: [temp.variadic]/5: "Each pack-expansion ... the names
 * of packs that are not part of a nested pack expansion", found by a walk
 * over a type or an expression that stops at the expansions inside it.
 */
#include "unexpanded.h"

namespace cplusplus::sema2
{

static void add(OwnedArray<UnexpandedPack> &packs,
                TemplateParameterPosition position)
{
    if (!position.pack)
        return;
    for (const UnexpandedPack &p : packs)
        if (p.parameter == position)
            return;
    packs.append({.parameter = position, .variable = none_value});
}

static void add(OwnedArray<UnexpandedPack> &packs, Declaration named)
{
    auto variable = named.as_variable();
    if (!variable || !variable->type().as_pack_expansion())
        return;
    for (const UnexpandedPack &p : packs)
        if (p.variable && *p.variable == named)
            return;
    packs.append({.parameter = none_value, .variable = named});
}

/* the template-arguments of the template-id recorded as `written`, and a
   template template-parameter it names */
static void in_template_id(const Context &context, SpecializationIndex written,
                           OwnedArray<UnexpandedPack> &packs)
{
    Specialization s = context.specialization(written);
    if (auto position = s.of().parameter_position())
        add(packs, *position);
    for (TemplateArgument argument : s.arguments())
        unexpanded_packs(context, argument, packs);
}

void unexpanded_packs(const Context &context, const TemplateArgument &pattern,
                      OwnedArray<UnexpandedPack> &packs)
{
    if (pattern.expansion)
        return;
    switch (pattern.kind) {
    case TemplateArgumentKind::Type:
        unexpanded_packs(context, context.bound_type(pattern.type), packs);
        return;
    case TemplateArgumentKind::Value:
        return;
    case TemplateArgumentKind::Expression:
        unexpanded_packs(context, context.expression(*pattern.dependent),
                         packs);
        return;
    case TemplateArgumentKind::Template:
        if (auto position =
                context.named_template(pattern).parameter_position())
            add(packs, *position);
        return;
    case TemplateArgumentKind::Pack:
        for (TemplateArgument element : context.elements(pattern).arguments())
            unexpanded_packs(context, element, packs);
        return;
    }
}

void unexpanded_packs(const Context &context, Type pattern,
                      OwnedArray<UnexpandedPack> &packs)
{
    if (!pattern.is_dependent() || pattern.as_pack_expansion())
        return;
    if (auto function = pattern.as_function_type()) {
        unexpanded_packs(context, function->return_type(), packs);
        for (Type parameter : function->parameter_types())
            unexpanded_packs(context, parameter, packs);
        return;
    }
    if (auto array = pattern.as_array()) {
        unexpanded_packs(context, array->element(), packs);
        if (array->has_dependent_bound())
            unexpanded_packs(
                context, context.expression(array->dependent_bound()), packs);
        return;
    }
    if (auto pointer = pattern.as_pointer()) {
        unexpanded_packs(context, pointer->pointee(), packs);
        return;
    }
    if (auto reference = pattern.as_reference()) {
        unexpanded_packs(context, reference->referred(), packs);
        return;
    }
    Type unqualified = pattern.unqualified();
    if (auto position = unqualified.as_template_parameter())
        add(packs, *position);
    else if (auto written = unqualified.as_dependent_specialization())
        in_template_id(context, *written, packs);
    else if (auto name = unqualified.as_dependent_name())
        unexpanded_packs(context, name->qualifier, packs);
    else if (auto made = unqualified.as_transformation())
        unexpanded_packs(context, made->operand, packs);
    else if (auto operand = unqualified.as_dependent_decltype())
        unexpanded_packs(context, context.expression(*operand), packs);
}

void unexpanded_packs(const Context &context, Expression pattern,
                      OwnedArray<UnexpandedPack> &packs)
{
    switch (pattern.kind()) {
    case ExpressionKind::TemplateParameterValue:
        add(packs, pattern.template_parameter());
        return;
    case ExpressionKind::Name:
        add(packs, pattern.named());
        return;
    case ExpressionKind::Dependent:
        if (pattern.dependent_form() == DependentForm::Expansion)
            return;
        /* (a binary fold's other operand is in no expansion) */
        if (pattern.dependent_form() == DependentForm::Fold) {
            if (pattern.operand_count() > 1)
                unexpanded_packs(context, pattern.operand(1), packs);
            return;
        }
        if (pattern.dependent_form() == DependentForm::Cast ||
            pattern.dependent_form() == DependentForm::Construct)
            unexpanded_packs(context, pattern.type(), packs);
        break;
    case ExpressionKind::SizeOf:
        if (pattern.counts_pack())
            return;
        if (auto operand = pattern.measured_operand())
            unexpanded_packs(context, *operand, packs);
        else
            unexpanded_packs(context, pattern.measured_type(), packs);
        return;
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
        unexpanded_packs(context, pattern.operand(), packs);
        return;
    case ExpressionKind::TypeTrait:
        for (Type argument : pattern.trait_arguments())
            unexpanded_packs(context, argument, packs);
        return;
    case ExpressionKind::VariableTemplateId:
        in_template_id(context, pattern.written_variable(), packs);
        return;
    case ExpressionKind::UnresolvedName:
        if (auto specified = pattern.type().as_dependent_specialization())
            in_template_id(context, *specified, packs);
        return;
    case ExpressionKind::DependentScopeName:
        unexpanded_packs(context, pattern.scoped_qualifier(), packs);
        return;
    case ExpressionKind::Requires:
        for (Parameter parameter :
             context.parameter_list(pattern.requirement_parameters()))
            unexpanded_packs(context, parameter.type, packs);
        break;
    case ExpressionKind::Requirement:
        if (pattern.requirement_kind() == RequirementKind::Type)
            unexpanded_packs(context, pattern.requirement_type(), packs);
        break;
    case ExpressionKind::Conversion:
    case ExpressionKind::ValueInitialize:
        unexpanded_packs(context, pattern.type(), packs);
        break;
    default:
        break;
    }
    for (Expression operand : pattern.operands())
        unexpanded_packs(context, operand, packs);
}

} // namespace cplusplus::sema2
