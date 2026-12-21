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

} // namespace cplusplus::sema2
