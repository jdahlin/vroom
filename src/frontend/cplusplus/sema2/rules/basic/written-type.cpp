/*
 * written-type.cpp: [impl.clang] a type as the program wrote it, read from
 * the tokens of its declaration (written-type.h).
 */
module;

#include <algorithm>
#include <string_view>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :rules_basic;
import :context;

extern "C++" {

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

/* where the argument of the template parameter `name` is, of a template that
   `d`, being instantiated, is made from */
struct NamedArgument {
    Specialization of;
    uint32_t position;
};

static Optional<NamedArgument> named_argument(const Context &context,
                                              Specialization made,
                                              std::string_view name)
{
    uint32_t next = 0;
    for (TemplateParameter parameter : made.of().origin().parameters()) {
        uint32_t position = next++;
        if (!parameter.name || position >= made.argument_count())
            continue;
        size_t length = 0;
        const char *spelled = context.spelling(*parameter.name, &length);
        if (std::string_view(spelled, length) == name)
            return NamedArgument{.of = made, .position = position};
    }
    return none_value;
}

static Optional<NamedArgument> named_argument(const Context &context,
                                              Declaration within,
                                              std::string_view name)
{
    Optional<Declaration> d = within;
    for (; d; d = d->scope().owner()) {
        Optional<Specialization> made;
        if (auto f = d->as_function())
            made = f->specialization();
        else if (auto c = d->as_class())
            made = c->specialization();
        if (!made)
            continue;
        if (auto found = named_argument(context, *made, name))
            return found;
    }
    return none_value;
}

/* `text` with the arguments of the template parameters it names, as clang
   names them; a pack's expansion with its elements */
template <class Within>
static void append_with_arguments(const Context &context, Within within,
                                  std::string_view text, DiagnosticText &out)
{
    size_t at = 0;
    while (at < text.size()) {
        size_t end = at;
        while (end < text.size() && is_word(text[end]))
            end++;
        if (end == at) {
            out.append(text.data() + at, 1);
            at++;
            continue;
        }
        auto named =
            named_argument(context, within, {text.data() + at, end - at});
        bool member = at >= 2 && text[at - 1] == ':' && text[at - 2] == ':';
        if (!named || member) {
            out.append(text.data() + at, end - at);
            at = end;
            continue;
        }
        Specialization of = named->of;
        if (of.argument(named->position).kind != TemplateArgumentKind::Pack) {
            context.append_template_argument(out, of, named->position);
            at = end;
            continue;
        }
        size_t dots = std::min(text.find("...", end), text.size());
        Specialization pack = of.elements(named->position);
        for (uint32_t i = 0; i < pack.argument_count(); i++) {
            if (i)
                out.append(", ");
            context.append_template_argument(out, pack, i);
            out.append(text.data() + end, dots - end);
        }
        if (!pack.argument_count())
            out.drop_separator();
        at = std::min(dots + 3, text.size());
    }
}

bool WrittenType::arguments_within(const Context &context, Location name,
                                   Specialization made, DiagnosticText &out)
{
    DiagnosticText written;
    if (made.of().depth() || !context.written_arguments(name, written))
        return false;
    append_with_arguments(context, made, {written.text(), written.size()}, out);
    return true;
}

WrittenType::WrittenType(Context &context, Class c)
{
    DiagnosticText canonical, written;
    context.format(canonical, "{}", Declaration(c));
    const Optional<Context::Initialized> &object = context.initialized;
    bool known = false;
    if (object && object->class_ == c) {
        if (object->declared)
            known = context.written_type_before(object->at, written);
        else
            known = context.written_type_from(object->at, written);
    }
    if (auto within = context.enclosing_function();
        known && within && context.instantiation_depth) {
        DiagnosticText named;
        append_with_arguments(context, Declaration(*within),
                              {written.text(), written.size()}, named);
        written.clear();
        written.append(named);
    }
    quote(canonical, written, known);
}

WrittenType::WrittenType(Context &context, Type type, StructuralPlace place)
{
    DiagnosticText canonical, written;
    context.format(canonical, "{}", type);
    bool known = false;
    if (place.id)
        known = context.written_type_before(*place.id, written);
    else if (place.argument)
        known = context.written_type_from(*place.argument, written, true);
    /* (what it is deduced to: clang says no more) */
    if (known && place.how == StructuralPlace::How::Deduced) {
        out.append("'");
        out.append(written);
        out.append("'");
        return;
    }
    quote(canonical, written, known);
    /* (the parameter's own type, with the arguments before it in it) */
    if (auto c = type.as_class();
        c && c->specialization() &&
        place.how == StructuralPlace::How::Substituted &&
        !std::string_view(out.text(), out.size()).contains(" (aka ")) {
        out.clear();
        out.append("'");
        context.append_typed_class(out, *c);
        out.append("'");
    }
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
} // extern "C++"
