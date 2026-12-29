/*
 * nullability.cpp: [ext:clang_nullability] (nullability.h).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <string_view>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

/* [impl.clang]: std's classes that take a nullability without the class
   attribute */
static bool nullable_in_std(const Context &context, Class c)
{
    static constexpr std::array<std::string_view, 9> names{
        "auto_ptr",  "coroutine_handle", "exception_ptr",
        "function",  "inout_ptr_t",      "move_only_function",
        "out_ptr_t", "shared_ptr",       "unique_ptr",
    };
    if (!declared_in_std(c))
        return false;
    size_t length = 0;
    const char *spelled = context.spelling(c.name(), &length);
    return std::ranges::find(names, std::string_view(spelled, length)) !=
           names.end();
}

bool takes_nullability(const Context &context, Type type)
{
    type = type.unqualified();
    if (type.as_pointer() || type.as_member_pointer() ||
        type.as_block_pointer())
        return true;
    auto c = type.as_class();
    if (!c)
        return false;
    /* (a specialization has its template's, instantiated or not) */
    Declaration declared = *c;
    if (auto specialization = c->specialization())
        if (auto pattern = specialization->of().pattern())
            declared = *pattern;
    return Declaration(*c).symbol_attributes().nullable ||
           declared.symbol_attributes().nullable ||
           nullable_in_std(context, *c);
}

Checked Nullability::add(SyntaxElement keyword)
{
    static constexpr std::array all{TypeTransformation::Nonnull,
                                    TypeTransformation::Nullable,
                                    TypeTransformation::NullableResult,
                                    TypeTransformation::NullUnspecified};
    for (TypeTransformation one : all) {
        const char *name = type_transformation_name(one);
        if (!context.spells(keyword, name))
            continue;
        if (which && *which != one)
            return context.ill_formed(
                keyword, "ext:clang_nullability",
                "nullability specifier '{}' conflicts with existing "
                "specifier '{}'",
                name, type_transformation_name(*which));
        if (which)
            context.warning(context.location(keyword), "nullability",
                            "duplicate nullability specifier '{}'", name);
        written = keyword;
        which = one;
        return done;
    }
    return context.not_yet(keyword, "ext:clang_nullability",
                           "this type-specifier");
}

Checked Nullability::qualifies(Type type)
{
    /* (a placeholder's type is deduced later: clang asks nothing of it) */
    if (!which || type.has_placeholder() || type.as_deduced_class() ||
        takes_nullability(context, type))
        return done;
    if (!type.is_dependent())
        return context.ill_formed(written, "ext:clang_nullability",
                                  "nullability specifier '{}' cannot be "
                                  "applied to non-pointer type '{}'",
                                  type_transformation_name(*which), type);
    TypeTransformationRules(context).check_later(*which, type);
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"
