/*
 * spelling.cpp: [impl.clang] "did you mean" (spelling.h).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include "frontend/spelling.h"

module cplusplus;

import :internal;
import :syntax;
import :context;
import :model;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

/* clang's AddKeywordsToConsumer: those that begin a type or an expression */
constexpr auto type_keywords = std::to_array<std::string_view>({
    "char",     "const",     "double",   "enum",   "float",    "int",
    "long",     "short",     "signed",   "struct", "union",    "unsigned",
    "void",     "volatile",  "bool",     "class",  "typename", "wchar_t",
    "char16_t", "char32_t",  "decltype", "extern", "inline",   "static",
    "typedef",  "constexpr",
});
constexpr auto value_keywords = std::to_array<std::string_view>({
    "true",
    "false",
    "sizeof",
    "delete",
    "new",
    "operator",
    "throw",
    "typeid",
    "alignof",
    "nullptr",
    "const_cast",
    "dynamic_cast",
    "return",
    "static_cast",
    "reinterpret_cast",
});

} // namespace

bool SpellingRules::fits(Declaration d) const
{
    bool type = d.as_class() || d.as_enumeration() || d.as_type_alias();
    auto parameter = d.as_template_parameter();
    if (parameter)
        type = *parameter == TemplateParameterKind::Type;
    switch (wanted) {
    case Wanted::Type:
        return type;
    case Wanted::Template:
        return static_cast<bool>(d.as_template());
    case Wanted::Namespace:
        return static_cast<bool>(d.as_namespace());
    case Wanted::Introduced:
        return !d.as_namespace();
    case Wanted::Value:
    case Wanted::Member:
        break;
    }
    if (d.as_namespace())
        return false;
    /* (T(x) is an expression) */
    if (type)
        return called && (!arguments || *arguments <= 1 || d.as_class());
    return !arguments || takes_arguments(d);
}

/* clang's FunctionCallFilterCCC: a function of as many parameters, or a
   pointer or reference to one; no object of a class */
bool SpellingRules::takes_arguments(Declaration d) const
{
    if (auto of = d.as_template())
        if (auto pattern = of->pattern())
            d = *pattern;
    if (d.as_class())
        return true;
    if (auto f = d.as_function())
        return f->parameters().size() >= *arguments &&
               f->parameters().required() <= *arguments;
    auto variable = d.as_variable();
    if (!variable)
        return false;
    Type t = variable->type();
    if (auto pointer = t.as_pointer())
        t = pointer->pointee();
    else if (auto reference = t.as_reference())
        t = reference->referred();
    auto function = t.as_function_type();
    if (!function)
        return false;
    uint32_t count = 0;
    for ([[maybe_unused]] Type parameter : function->parameter_types())
        count++;
    return count == *arguments;
}

void SpellingRules::members(Scope region)
{
    for (Declaration d : region) {
        if (!d.name().is_identifier() || d.name() == *written)
            continue;
        size_t length = 0;
        const char *text = context.spelling(d.name(), &length);
        std::string_view name(text, length);
        if (name.empty() || !search.is_close(name))
            continue;
        /* (what a using-declaration names; none: a friend's alone) */
        auto named = region.find(d.name());
        if (!named || named->is_hidden())
            continue;
        /* (each of a function's overloads is asked) */
        if (d.as_function() && !d.is_hidden())
            named = d;
        if (fits(*named) && search.offer(name))
            meant = named;
    }
}

void SpellingRules::members_and_bases(Class of, uint32_t depth)
{
    members(of.members());
    if (depth == 0 || !of.is_defined())
        return;
    for (BaseClass base : of.bases())
        members_and_bases(base.base, depth - 1);
}

/* as a base's base is looked in: no cycle, and far enough */
static constexpr uint32_t base_depth = 16;

void SpellingRules::visible()
{
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        auto directive = region->first_directive();
        while (directive)
            members(context.next_directive(directive).members());
        auto owner = region->owner();
        if (auto of = owner ? owner->as_class() : none_value)
            members_and_bases(*of, base_depth);
        else
            members(*region);
        for (auto n = region->first_inline_namespace(); n; n = n->next_inline())
            members(n->members());
    }
    keywords();
}

void SpellingRules::keywords()
{
    if (wanted == Wanted::Type)
        for (std::string_view name : type_keywords)
            if (search.is_close(name) && search.offer(name))
                meant = none_value;
    auto function = context.scope().function();
    if (wanted == Wanted::Value && function &&
        function->scope().kind() == ScopeKind::Class &&
        search.is_close("this") && search.offer("this"))
        meant = none_value;
    if (wanted == Wanted::Value && !called)
        for (std::string_view name : value_keywords)
            if (search.is_close(name) && search.offer(name))
                meant = none_value;
}

Failed SpellingRules::report(const char *rule, const char *message)
{
    std::string_view name = search.correction();
    DiagnosticText text;
    text.append(message);
    text.append("; did you mean '");
    text.append(name.data(), name.size());
    text.append("'?");
    DiagnosticText replacement;
    replacement.append(name.data(), name.size());
    Failed failed = context.ill_formed(*at, rule, text.text(),
                                       {.replacement = replacement.text()});
    if (meant)
        context.note(meant->where(), "'{}' declared here", meant->name());
    return failed;
}

Failed SpellingRules::undeclared(SyntaxElement id, const char *rule,
                                 const char *message, Wanted what)
{
    at = context.location(id);
    written = context.name(id);
    if (context.is_trapping() || !written->is_identifier())
        return context.ill_formed(*at, rule, message);
    wanted = what;
    called = context.is_before_parenthesis(*at);
    if (called && what == Wanted::Value)
        arguments = context.written_argument_count(*at);
    size_t length = 0;
    const char *text = context.spelling(*written, &length);
    if (context.spelling_limit.takes_one()) {
        search = frontend::SpellingSearch({text, length});
        visible();
        if (!search.correction().empty())
            return report(rule, message);
    }
    DiagnosticText name;
    name.append(text, length);
    return context.ill_formed(*at, rule, message, {.undeclared = name.text()});
}

Failed SpellingRules::not_member(SyntaxElement id, QualifiedRegion region,
                                 const char *rule, const char *message,
                                 Wanted what)
{
    at = context.location(id);
    written = context.name(id);
    if (context.is_trapping() || !written->is_identifier() ||
        !context.spelling_limit.takes_one())
        return context.ill_formed(*at, rule, message);
    wanted = what;
    called = context.is_before_parenthesis(*at);
    size_t length = 0;
    const char *text = context.spelling(*written, &length);
    search = frontend::SpellingSearch({text, length});
    auto owner = region.owner();
    if (auto of = owner ? owner->as_class() : none_value)
        members_and_bases(*of, base_depth);
    else
        members(region.members());
    if (search.correction().empty())
        return context.ill_formed(*at, rule, message);
    return report(rule, message);
}

} // namespace cplusplus::sema

} // extern "C++"
