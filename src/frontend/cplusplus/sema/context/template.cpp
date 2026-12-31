/*
 * template.cpp: what the analysis establishes of a declared template
 * (model/template.h's mutations): its pattern, whether it is a concept,
 * and its template-head's constraints, written in the context's storage.
 * Whether a declaration may do any of these is the template rules' to
 * decide.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* (the template's record, to change in place: the owner checked by the
   context) */
auto &Template::mutable_record(Context &context) const
{
    return context.get_record(*this);
}

void Context::add_preferred_name(Template of, Declaration alias)
{
    preferred_typedefs.append({.of = of.index(), .alias = alias.index()});
}

Optional<Declaration> Context::preferred_name(Template of, Type denoted) const
{
    for (PreferredName one : preferred_typedefs) {
        if (!(one.of == of.index()))
            continue;
        Declaration alias(storage, one.alias);
        if (*alias.as_type_alias() == denoted)
            return alias;
    }
    return none_value;
}

void Template::set_pattern(Context &context, Declaration pattern) const
{
    auto &record = mutable_record(context);
    record.pattern = pattern.index();
    if (auto c = pattern.as_class())
        context.get_record(*c).templated_by = index();
}

void Template::define_by(Context &context, Template friend_) const
{
    auto &record = mutable_record(context);
    record.defined_by = friend_.index();
}

void Template::specialize_by(Context &context, Template head) const
{
    HackTypeLock hack;
    context.storage.specialized_heads.append(
        {.of = index(), .head = head.index()});
}

void Template::declare_key(Context &context, ClassKey key) const
{
    mutable_record(context).key = key;
}

void Template::mark_concept(Context &context) const
{
    auto &record = mutable_record(context);
    record.concept_ = true;
}

void Template::constrain(Context &context,
                         const TemplateConstraints &head) const
{
    auto &record = mutable_record(context);
    if (head.joined)
        record.constraint = head.joined->index();
    if (head.requires_clause)
        record.requires_clause = head.requires_clause->index();
    if (head.trailing)
        record.trailing_requires_clause = head.trailing->index();
}

void Template::mark_guide_of(Context &context, Declaration constructor) const
{
    mutable_record(context).guide_of = constructor.index();
}

void Context::add_guide(Template of, Declaration guide, GuideKind kind)
{
    Storage::TemplateRecord &record = get_record(of);
    guides.append(
        {.declared = guide.index(), .kind = kind, .earlier = record.guides});
    record.guides = guides.size();
}

bool Context::begin_implicit_guides(Template of)
{
    Storage::TemplateRecord &record = get_record(of);
    bool begun = record.implicit_guides;
    record.implicit_guides = true;
    return !begun;
}

uint32_t Context::last_guide(Template of)
{
    return get_record(of).guides;
}

/* [temp.dep.type]/1, /7.1: whether `type`, itself not dependent in the
   model, is made of a class or an enumeration of the current instantiation */
static bool of_current_instantiation(Type type)
{
    if (auto pointer = type.as_pointer())
        return of_current_instantiation(pointer->pointee());
    if (auto reference = type.as_reference())
        return of_current_instantiation(reference->referred());
    if (auto array = type.as_array())
        return of_current_instantiation(array->element());
    if (auto pointer = type.as_member_pointer())
        return of_current_instantiation(pointer->class_type()) ||
               of_current_instantiation(pointer->member_type());
    if (auto function = type.as_function_type()) {
        bool found = of_current_instantiation(function->return_type());
        for (Type parameter : function->parameter_types())
            found = found || of_current_instantiation(parameter);
        return found;
    }
    /* (a closure type of an instantiation is in the template's scope) */
    if (auto enumeration = type.as_enumeration())
        return enumeration->is_pattern();
    auto c = type.as_class();
    return c && c->is_pattern();
}

bool Context::is_dependent(const TemplateArgument &argument) const
{
    if (argument.expansion)
        return true;
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        return bound_type(argument.type).is_dependent() ||
               of_current_instantiation(bound_type(argument.type));
    case TemplateArgumentKind::Value:
        return false;
    case TemplateArgumentKind::Expression:
    case TemplateArgumentKind::DependentTemplate:
        return true;
    case TemplateArgumentKind::Template: {
        /* [temp.dep.temp]/4: a template parameter, or a member of a dependent
           type: the class template's that is being defined */
        Template named = named_template(argument);
        return named.parameter_position().has_value() ||
               named.scope().is_templated();
    }
    case TemplateArgumentKind::Pack:
        break;
    }
    bool dependent = false;
    for (TemplateArgument element : elements(argument).arguments())
        dependent = dependent || is_dependent(element);
    return dependent;
}

bool Context::awaits_instantiation(const TemplateArgument &argument) const
{
    if (argument.kind != TemplateArgumentKind::Expression)
        return is_dependent(argument);
    Expression e = expression(*argument.dependent);
    return argument.expansion || e.is_type_dependent() ||
           e.is_value_dependent();
}

} // namespace cplusplus::sema

} // extern "C++"
