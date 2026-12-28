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

WrittenType::WrittenType(Context &context, Class c)
{
    DiagnosticText canonical, written;
    context.format(canonical, "{}", Declaration(c));
    const Optional<Context::Initialized> &object = context.initialized;
    bool known = false;
    /* (an instantiation's names template parameters) */
    if (!context.instantiation_depth && object && object->class_ == c &&
        !object->cast_from) {
        if (object->declared)
            known = context.written_type_before(object->at, written);
        else
            known = context.written_type_from(object->at, written);
    }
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
