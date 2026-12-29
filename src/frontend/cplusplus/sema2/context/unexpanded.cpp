/*
 * unexpanded.cpp: [temp.variadic]/5: "Each pack-expansion ... the names
 * of packs that are not part of a nested pack expansion", found by a walk
 * over a type or an expression that stops at the expansions inside it.
 */
module;

#include <initializer_list>
module cplusplus;

import :internal;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

static void add(UnexpandedPacks &packs, UnexpandedPack named)
{
    TemplateParameterPosition position = *named.parameter;
    if (!position.pack && !packs.every)
        return;
    for (const UnexpandedPack &p : packs)
        if (p.parameter == position)
            return;
    packs.append(named);
}

static void add(UnexpandedPacks &packs, TemplateParameterPosition position)
{
    add(packs, UnexpandedPack{.parameter = position, .variable = none_value});
}

bool names_pack(Declaration named)
{
    if (auto variable = named.as_variable())
        return variable->type().as_pack_expansion().has_value();
    auto member = named.as_data_member();
    return member && member->type().as_pack_expansion();
}

static void add(UnexpandedPacks &packs, Declaration named)
{
    if (!names_pack(named))
        return;
    for (const UnexpandedPack &p : packs)
        if (p.variable && *p.variable == named)
            return;
    packs.append({.parameter = none_value, .variable = named});
}

/* the template-arguments of the template-id recorded as `written`, and a
   template template-parameter it names */
static void in_template_id(const Context &context, SpecializationIndex written,
                           UnexpandedPacks &packs)
{
    Specialization s = context.specialization(written);
    if (auto position = s.of().parameter_position())
        add(packs, *position);
    for (TemplateArgument argument : s.arguments())
        unexpanded_packs(context, argument, packs);
}

/* those of a lambda-expression's body: its statements' expressions and
   variables */
struct StatementPacks {
    const Context &context;
    UnexpandedPacks &packs;
    void add(Optional<Expression> e)
    {
        if (e)
            unexpanded_packs(context, *e, packs);
    }
    void declares(Variable v)
    {
        unexpanded_packs(context, v.type(), packs);
        add(v.initializer());
    }
    void operator()(Statement s)
    {
        switch (s.kind()) {
        case StatementKind::Declaration:
            for (Variable v : s.variables())
                declares(v);
            break;
        case StatementKind::RangeFor:
            unexpanded_packs(context, s.range_declared_type(), packs);
            add(s.range_variable().initializer());
            break;
        case StatementKind::Handler:
            if (auto caught = s.caught_type())
                unexpanded_packs(context, *caught, packs);
            break;
        default:
            break;
        }
        each_in_header(s, *this);
        each_substatement(s, *this);
    }
};

void unexpanded_packs(const Context &context, Statement pattern,
                      UnexpandedPacks &packs)
{
    StatementPacks visit{.context = context, .packs = packs};
    visit(pattern);
}

void unexpanded_in_head(const Context &context, Template of,
                        UnexpandedPacks &packs)
{
    UnexpandedPacks named;
    named.every = packs.every;
    for (TemplateParameter parameter : of.parameters()) {
        if (parameter.kind == TemplateParameterKind::NonType)
            unexpanded_packs(context, context.bound_type(parameter.type),
                             named);
        /* (a pack's: an expansion) */
        if (parameter.kind == TemplateParameterKind::Template &&
            !parameter.pack)
            unexpanded_in_head(context, context.parameter_template(parameter),
                               named);
        if (parameter.type_constraint)
            unexpanded_packs(
                context, context.expression(*parameter.type_constraint), named);
        if (!parameter.default_argument)
            continue;
        if (parameter.default_value)
            unexpanded_packs(
                context, context.expression(*parameter.default_value), named);
        else if (parameter.kind != TemplateParameterKind::NonType &&
                 !parameter.default_template)
            unexpanded_packs(context,
                             context.bound_type(parameter.default_type), named);
    }
    for (Optional<Expression> clause :
         {of.requires_clause(), of.trailing_requires_clause()})
        if (clause)
            unexpanded_packs(context, *clause, named);
    for (const UnexpandedPack &pack : named)
        if (pack.variable)
            add(packs, *pack.variable);
        else if (pack.parameter->depth < of.depth())
            add(packs, *pack.parameter);
}

/* [temp.variadic]/5: a lambda-expression's: of its captures (one with an
   ellipsis is an expansion of its own), its lambda-declarator and its
   body */
static void in_lambda(const Context &context, Class type,
                      UnexpandedPacks &packs)
{
    Closure closure = *type.closure();
    UnexpandedPacks inside;
    inside.every = packs.every;
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c)) {
        Capture capture = closure.capture(*c);
        if (!capture.kind.expansion || packs.every)
            unexpanded_packs(context, capture.initializer, inside);
    }
    if (auto call = closure.call_operator())
        if (auto of = call->as_template())
            unexpanded_in_head(context, *of, inside);
    if (auto call = closure.call_function()) {
        for (Parameter parameter : call->parameters())
            unexpanded_packs(context, parameter.type, inside);
        unexpanded_packs(context, call->declared_return_type(), inside);
        if (auto body = call->body())
            unexpanded_packs(context, *body, inside);
    }
    for (auto at = closure.first_pack(); at; at = closure.next_pack(*at)) {
        ClosurePack pack = closure.pack(*at);
        if (pack.parameter)
            add(packs, *pack.parameter);
        else
            add(packs, *pack.variable);
    }
    /* (its own members are what its captures' initializers name) */
    for (const UnexpandedPack &pack : inside) {
        if (!pack.variable) {
            add(packs, *pack.parameter);
            continue;
        }
        auto owner = pack.variable->scope().owner();
        if (!owner || *owner != Declaration(type))
            add(packs, *pack.variable);
    }
}

void unexpanded_packs(const Context &context, const TemplateArgument &pattern,
                      UnexpandedPacks &packs)
{
    if (pattern.expansion && !packs.every)
        return;
    switch (pattern.kind) {
    case TemplateArgumentKind::Type:
    case TemplateArgumentKind::DependentTemplate:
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
                      UnexpandedPacks &packs)
{
    /* (a class template's pattern is no dependent type by itself, and a
       pointer or reference to it none either) */
    if (packs.every) {
        Type named = pattern;
        while (true) {
            if (auto pointer = named.as_pointer())
                named = pointer->pointee();
            else if (auto reference = named.as_reference())
                named = reference->referred();
            else if (auto array = named.as_array())
                named = array->element();
            else
                break;
        }
        if (auto c = named.unqualified().as_class())
            if (Declaration(*c).scope().is_template_parameters())
                packs.current_instantiation = true;
    }
    if (!pattern.is_dependent())
        return;
    if (auto expanded = pattern.as_pack_expansion()) {
        if (packs.every)
            unexpanded_packs(context, *expanded, packs);
        return;
    }
    if (auto function = pattern.as_function_type()) {
        unexpanded_packs(context, function->return_type(), packs);
        if (function->qualifiers().dependent_noexcept)
            unexpanded_packs(
                context, context.expression(function->dependent_exception()),
                packs);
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
    if (auto vector = pattern.as_vector()) {
        unexpanded_packs(context, vector->element(), packs);
        if (vector->has_dependent_size())
            unexpanded_packs(
                context, context.expression(vector->dependent_size()), packs);
        return;
    }
    if (auto atomic = pattern.as_atomic()) {
        unexpanded_packs(context, atomic->value(), packs);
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
    if (auto member = pattern.as_member_pointer()) {
        unexpanded_packs(context, member->class_type(), packs);
        unexpanded_packs(context, member->member_type(), packs);
        return;
    }
    /* [ext:clang_pack_indexing]: the pack an index names one element of is
       expanded by it: what is left is the index's */
    if (auto indexed = pattern.as_pack_indexed()) {
        unexpanded_packs(context, context.expression(pattern.pack_index()),
                         packs);
        if (packs.every)
            unexpanded_packs(context, *indexed, packs);
        return;
    }
    Type unqualified = pattern.unqualified();
    if (auto position = unqualified.as_template_parameter())
        add(packs, UnexpandedPack{.parameter = *position,
                                  .variable = none_value,
                                  .type = unqualified});
    else if (auto written = unqualified.as_dependent_specialization())
        in_template_id(context, *written, packs);
    else if (auto name = unqualified.as_dependent_name()) {
        unexpanded_packs(context, name->qualifier, packs);
        /* ([temp.names]: a member template-id's arguments are the name's) */
        /* (their template is not known: the arguments alone) */
        if (name->arguments)
            for (TemplateArgument argument :
                 context.specialization(*name->arguments).arguments())
                unexpanded_packs(context, argument, packs);
    } else if (auto made = unqualified.as_transformation())
        unexpanded_packs(context, made->operand, packs);
    else if (auto operand = unqualified.as_dependent_decltype())
        unexpanded_packs(context, context.expression(*operand), packs);
    /* (a constrained placeholder's: its type-constraint's arguments) */
    else if (auto constraint = unqualified.placeholder_constraint())
        in_template_id(context, *constraint, packs);
    /* (a template template parameter's placeholder, [dcl.type.class.deduct]) */
    else if (auto of = unqualified.as_deduced_class())
        if (auto parameter = of->parameter_position())
            add(packs, *parameter);
}

void unexpanded_packs(const Context &context, Expression pattern,
                      UnexpandedPacks &packs)
{
    if (packs.types)
        unexpanded_packs(context, pattern.type(), packs);
    switch (pattern.kind()) {
    case ExpressionKind::TemplateParameterValue:
        add(packs, UnexpandedPack{.parameter = pattern.template_parameter(),
                                  .variable = none_value,
                                  .value = pattern});
        return;
    case ExpressionKind::Name:
        add(packs, pattern.named());
        return;
    /* (a closure type's member that captures a pack) */
    case ExpressionKind::Member:
        add(packs, pattern.accessed_member());
        break;
    case ExpressionKind::Lambda:
        in_lambda(context, pattern.lambda_type(), packs);
        return;
    case ExpressionKind::New:
    case ExpressionKind::DynamicCast:
        unexpanded_packs(context, pattern.type(), packs);
        break;
    case ExpressionKind::Destroy:
        unexpanded_packs(context, pattern.destroyed_type(), packs);
        break;
    case ExpressionKind::TypeId:
        unexpanded_packs(context, pattern.identified_type(), packs);
        break;
    case ExpressionKind::Dependent:
        if (packs.every)
            unexpanded_packs(context, pattern.type(), packs);
        else if (pattern.dependent_form() == DependentForm::Expansion)
            return;
        if (pattern.dependent_form() == DependentForm::PackIndex &&
            !packs.every) {
            unexpanded_packs(context, pattern.operand(1), packs);
            return;
        }
        /* (a binary fold's other operand is in no expansion) */
        if (pattern.dependent_form() == DependentForm::Fold && !packs.every) {
            if (pattern.operand_count() > 1)
                unexpanded_packs(context, pattern.operand(1), packs);
            return;
        }
        if (pattern.dependent_form() == DependentForm::Cast ||
            pattern.dependent_form() == DependentForm::Construct ||
            (pattern.dependent_form() == DependentForm::GenericSelection &&
             !pattern.dependent_operator()) ||
            (pattern.dependent_form() == DependentForm::GenericAssociation &&
             !pattern.dependent_operator()))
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
    case ExpressionKind::BlockLiteral:
    case ExpressionKind::ConstantProbe:
        unexpanded_packs(context, pattern.operand(), packs);
        return;
    case ExpressionKind::TypeTrait:
        for (Type argument : pattern.trait_arguments())
            unexpanded_packs(context, argument, packs);
        if (auto operand = pattern.trait_operand())
            unexpanded_packs(context, *operand, packs);
        return;
    case ExpressionKind::VariableTemplateId:
        in_template_id(context, pattern.written_variable(), packs);
        return;
    /* (a function template's template-id, `&` before it or not) */
    case ExpressionKind::OverloadSet:
        if (auto written = pattern.overload_arguments())
            in_template_id(context, *written, packs);
        break;
    case ExpressionKind::UnresolvedName:
        if (auto specified = pattern.type().as_dependent_specialization())
            in_template_id(context, *specified, packs);
        return;
    /* (the name's qualifier, and its template arguments) */
    case ExpressionKind::DependentScopeName:
        unexpanded_packs(context, pattern.dependent_named(), packs);
        return;
    /* (E1.name<args>: the name's, then the object's) */
    case ExpressionKind::DependentMember:
        unexpanded_packs(context, pattern.dependent_named(), packs);
        break;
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

bool is_dedup_pack(const Context &context, Type pattern)
{
    return context.dedup_pack_of(pattern).has_value();
}

bool is_dedup_pack(const Context &context, const TemplateArgument &pattern)
{
    return pattern.kind == TemplateArgumentKind::Type &&
           is_dedup_pack(context, context.bound_type(pattern.type));
}

} // namespace cplusplus::sema2

} // extern "C++"
