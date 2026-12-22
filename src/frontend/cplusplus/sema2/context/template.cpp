/*
 * template.cpp: what the analysis establishes of a declared template
 * (model/template.h's mutations): its pattern, whether it is a concept,
 * and its template-head's constraints, written in the context's storage.
 * Whether a declaration may do any of these is the template rules' to
 * decide.
 */
#include "context.h"

namespace cplusplus::sema2
{

/* (the template's record, to change in place: the owner checked by the
   context) */
auto &Template::mutable_record(Context &context) const
{
    return context.get_record(*this);
}

void Template::set_pattern(Context &context, Declaration pattern) const
{
    auto &record = mutable_record(context);
    record.pattern = pattern.index();
}

void Template::define_by(Context &context, Template friend_) const
{
    auto &record = mutable_record(context);
    record.defined_by = friend_.index();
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

/* [temp.dep.type]/1, /7.1: whether `type`, itself not dependent in the
   model, is made of a class of the current instantiation */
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
        return true;
    case TemplateArgumentKind::Template:
        return named_template(argument).parameter_position().has_value();
    case TemplateArgumentKind::Pack:
        break;
    }
    bool dependent = false;
    for (TemplateArgument element : elements(argument).arguments())
        dependent = dependent || is_dependent(element);
    return dependent;
}

} // namespace cplusplus::sema2
