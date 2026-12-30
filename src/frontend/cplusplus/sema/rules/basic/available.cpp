/*
 * available.cpp: what a use of a declaration is warned of or refused for: the
 * attributes deprecated ([dcl.attr.deprecated]) and unavailable
 * ([ext:gnu_attributes]).
 */
module;

#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :rules_basic;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [impl.clang] what a use of `used` is one of: a typedef-name's class or
   enumeration, or an enumerator's enumeration, where that is the deprecated
   one; none: neither is */
static Optional<Declaration> deprecated_entity(Declaration used)
{
    if (used.use_advice().deprecated)
        return used;
    Optional<Declaration> named;
    if (auto enumerator = used.as_enumerator()) {
        named = enumerator->enumeration();
    } else if (auto type = used.as_type_alias()) {
        if (auto c = type->as_class())
            named = *c;
        else if (auto e = type->as_enumeration())
            named = *e;
    }
    if (named && named->use_advice().deprecated)
        return named;
    return none_value;
}

/* clang's name of a declaration in a warning: not qualified, a
   specialization's with its arguments */
static void append_used_name(Context &context, DiagnosticText &out,
                             Declaration used)
{
    Optional<Specialization> made;
    if (auto c = used.as_class())
        made = c->specialization();
    if (auto v = used.as_variable())
        made = v->specialization();
    if (auto f = used.as_function()) {
        if (f->is_constructor())
            used = *f->object_class();
        else
            made = f->specialization();
    }
    context.format(out, "{}", MemberName{used});
    if (made)
        context.append_template_arguments(out, *made);
}

static void warn_deprecated(Context &context, Context::DeprecatedUse use)
{
    Declaration used = context.declaration(use.used);
    Declaration entity = deprecated_entity(used).value_or(used);
    DiagnosticText name;
    append_used_name(context, name, used);
    DiagnosticText marked;
    append_used_name(context, marked, entity);
    auto message = entity.use_advice().deprecated_message;
    if (message)
        context.warning(use.at, "deprecated-declarations",
                        "'{}' is deprecated: {}", name.text(), *message);
    else
        context.warning(use.at, "deprecated-declarations", "'{}' is deprecated",
                        name.text());
    context.note(entity.where(),
                 "'{}' has been explicitly marked deprecated here",
                 marked.text());
}

/* [dcl.attr.deprecated]/4: "Implementations may use the deprecated attribute
   to produce a diagnostic message in case the program refers to a name or
   entity other than to declare it" (clang: but in a deprecated one) */
static void deprecated_use(Context &context, Location at, Declaration used)
{
    if (!deprecated_entity(used))
        return;
    if (auto in = context.enclosing_function();
        in && in->use_advice().deprecated)
        return;
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
        if (auto owner = s->owner(); owner && owner->use_advice().deprecated)
            return;
    Context::DeprecatedUse use{.used = used.index(), .at = at};
    const auto &place = context.deprecated_place;
    if (place.waits && place.depth == context.instantiation_depth)
        context.deprecated_uses.append(use);
    else
        warn_deprecated(context, use);
}

DeprecatedUses::DeprecatedUses(Context &context, bool waits)
    : context(context),
      place(context.deprecated_place, {.waits = waits,
                                       .depth = context.instantiation_depth,
                                       .deprecated = false}),
      from(context.deprecated_uses.size())
{
}

DeprecatedUses::~DeprecatedUses()
{
    if (!context.deprecated_place.deprecated)
        for (uint32_t i = from; i < context.deprecated_uses.size(); i++)
            warn_deprecated(context, context.deprecated_uses[i]);
    context.deprecated_uses.truncate(from);
}

Checked available(Context &context, Location at, Declaration used)
{
    if (used.is_plain_variable() || used.is_plain_function())
        return done;
    if (!context.is_trapping())
        deprecated_use(context, at, used);
    if (!used.asks(SymbolRequest::Unavailable) || context.within.unavailable)
        return done;
    if (auto in = context.enclosing_function();
        in && in->asks(SymbolRequest::Unavailable))
        return done;
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
        if (auto owner = s->owner(); owner && owner->as_class() &&
                                     owner->asks(SymbolRequest::Unavailable))
            return done;
    /* (whether it makes a substitution fail) */
    if (context.is_trapping())
        return context.not_yet(at, "ext:gnu_attributes",
                               "an unavailable declaration in a substitution");
    /* (clang names a constructor by its class) */
    Name name = used.name();
    if (auto f = used.as_function(); f && f->is_constructor())
        name = Declaration(*f->object_class()).name();
    Optional<Name> message = used.unavailable_message();
    Optional<Failed> failed;
    if (message)
        failed = context.ill_formed(at, "ext:gnu_attributes",
                                    "'{}' is unavailable: {}", name, *message);
    else
        failed = context.ill_formed(at, "ext:gnu_attributes",
                                    "'{}' is unavailable", name);
    context.note(used.where(),
                 "'{}' has been explicitly marked unavailable here", name);
    return *failed;
}

} // namespace cplusplus::sema
} // extern "C++"
