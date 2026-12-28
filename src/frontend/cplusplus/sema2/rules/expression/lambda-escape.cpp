/*
 * lambda-escape.cpp: [impl.vcc] -Wlambda-escape (lambda-escape.h).
 */
module;

module cplusplus;

import :internal;
import :rules_expression;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

static bool captures_by_reference(Class c)
{
    auto closure = c.closure();
    if (!closure)
        return false;
    for (auto at = closure->first_capture(); at;
         at = closure->next_capture(*at)) {
        Capture capture = closure->capture(*at);
        /* (`this` too: the object is captured by reference) */
        if (capture.member.type().as_reference() ||
            (capture.kind.object && !capture.kind.by_copy))
            return true;
    }
    return false;
}

/* (`met`: the classes asked, each once whatever the paths to it) */
static bool keeps_reference(Class c, IndexSet<DeclarationIndex> &met)
{
    if (!met.insert(c.index()))
        return false;
    if (captures_by_reference(c))
        return true;
    if (auto closure = c.closure())
        for (auto at = closure->first_capture(); at;
             at = closure->next_capture(*at))
            if (auto held = closure->capture(*at).member.type().as_class();
                held && captures_by_reference(*held))
                return true;
    for (BaseClass base : c.bases())
        if (keeps_reference(base.base, met))
            return true;
    return false;
}

/* `type` is such a closure's, or a reference or pointer to one */
static bool is_reference_closure(Type type)
{
    Type of = type;
    if (auto reference = type.as_reference())
        of = reference->referred();
    else if (auto pointer = type.as_pointer())
        of = pointer->pointee();
    auto c = of.as_class();
    IndexSet<DeclarationIndex> met;
    return c && keeps_reference(*c, met);
}

void LambdaEscapes::escapes(Location at, const char *how)
{
    DiagnosticText message;
    context.format(message,
                   "a lambda that captures by reference escapes its scope: {}",
                   how);
    context.optional_warning(at, "lambda-escape", message.text());
}

void LambdaEscapes::unit()
{
    if (!context.enables("lambda-escape"))
        return;
    for (DeclarationIndex i : context.declaration_indexes()) {
        Declaration d = context.declaration(i);
        if (d.is_pattern())
            continue;
        auto owner = d.scope().owner();
        bool of_closure =
            owner && owner->as_class() && owner->as_class()->is_closure();
        if (auto member = d.as_data_member()) {
            if (!of_closure && is_reference_closure(member->type()))
                escapes(d.where(), "field");
        } else if (auto variable = d.as_variable()) {
            if (variable->storage_duration() != StorageDuration::Automatic &&
                is_reference_closure(variable->type()))
                escapes(d.where(), "static");
        } else if (auto function = d.as_function()) {
            /* (a deduction guide, never defined, returns no object) */
            if (!of_closure && function->is_defined() &&
                !function->is_implicit() &&
                is_reference_closure(function->return_type()))
                escapes(d.where(), "return");
        }
    }
}

void LambdaEscapes::allocated(Location at, Type allocated)
{
    if (is_reference_closure(allocated))
        escapes(at, "new");
}

void LambdaEscapes::converted(Location at, Type from, Type to)
{
    auto target = to.as_pointer();
    if (!target || !from.as_pointer())
        return;
    Type raw = target->pointee();
    if (!raw.is_void() && !raw.is_byte_character())
        return;
    if (is_reference_closure(from))
        escapes(at, "cast");
}

} // namespace cplusplus::sema2

} // extern "C++"
