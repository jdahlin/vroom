/*
 * written-type.cpp: [impl.clang] a type as the program wrote it, read from
 * the tokens of its declaration (written-type.h).
 */
#include "written-type.h"

namespace cplusplus::sema2
{

static bool is_word(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* `text` without its nested-name-specifiers, into `out` */
static void append_unqualified(DiagnosticText &out, std::string_view text)
{
    size_t at = 0;
    while (at < text.size()) {
        size_t end = at;
        while (end < text.size() && is_word(text[end]))
            end++;
        if (end + 1 < text.size() && text[end] == ':' && text[end + 1] == ':') {
            at = end + 2;
            continue;
        }
        if (end == at)
            end++;
        out.append(text.data() + at, end - at);
        at = end;
    }
}

/* whether `text` has the name of a parameter of a template that `d`, being
   instantiated, is made from: clang names its argument there */
static bool names_parameter(const Context &context, Optional<Declaration> d,
                            std::string_view text)
{
    for (; d; d = d->scope().owner()) {
        Optional<Specialization> made;
        if (auto f = d->as_function())
            made = f->specialization();
        else if (auto c = d->as_class())
            made = c->specialization();
        if (!made)
            continue;
        for (TemplateParameter parameter : made->of().origin().parameters()) {
            if (!parameter.name)
                continue;
            size_t length = 0;
            const char *spelled = context.spelling(*parameter.name, &length);
            std::string_view name(spelled, length);
            for (size_t at = text.find(name); at != std::string_view::npos;
                 at = text.find(name, at + 1))
                if ((!at || !is_word(text[at - 1])) &&
                    (at + length == text.size() || !is_word(text[at + length])))
                    return true;
        }
    }
    return false;
}

WrittenType::WrittenType(Context &context, Class c)
{
    DiagnosticText canonical, written;
    context.format(canonical, "{}", Declaration(c));
    const Optional<Context::Initialized> &object = context.initialized;
    bool known = false;
    if (object && object->class_ == c && !object->cast_from) {
        if (object->declared)
            known = context.written_type_before(object->at, written);
        else
            known = context.written_type_from(object->at, written);
    }
    if (auto within = context.enclosing_function();
        known && within && context.instantiation_depth)
        known = !names_parameter(context, Declaration(*within),
                                 {written.text(), written.size()});
    quote(canonical, written, known);
}

WrittenType::WrittenType(Context &context, Type type, Optional<Location> id)
{
    DiagnosticText canonical, written;
    context.format(canonical, "{}", type);
    bool known = id && context.written_type_before(*id, written);
    quote(canonical, written, known);
}

void WrittenType::quote(const DiagnosticText &canonical,
                        const DiagnosticText &written, bool known)
{
    out.append("'");
    if (!known) {
        out.append(canonical);
        out.append("'");
        return;
    }
    out.append(written);
    out.append("'");
    /* (an alias names it: clang says which class that is) */
    DiagnosticText as_written, as_named;
    std::string_view name(written.text(), written.size());
    bool is_const = name.starts_with("const ");
    if (is_const)
        name.remove_prefix(6);
    append_unqualified(as_written, name);
    append_unqualified(as_named, {canonical.text(), canonical.size()});
    if (std::string_view(as_written.text(), as_written.size()) ==
        std::string_view(as_named.text(), as_named.size()))
        return;
    out.append(" (aka '");
    if (is_const)
        out.append("const ");
    out.append(canonical);
    out.append("')");
}

} // namespace cplusplus::sema2
