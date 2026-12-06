/*
 * predefined-macros.cpp: [cpp.predefined] Predefined macro names, and the
 * operators of conditional inclusion that act as macro names ([cpp.cond]/7:
 * "The #ifdef and #ifndef directives, and the defined conditional
 * inclusion operator, shall treat __has_include and __has_cpp_attribute as
 * if they were the names of defined macros").
 *
 * The macros whose replacement never changes ([cpp.predefined]/3: "The
 * values of the predefined macros (except for __FILE__ and __LINE__) remain
 * constant throughout the translation unit") are [impl.clang] clang's for the documented
 * target in the edition and mode in effect (preprocessor/predefined-macros.inc,
 * taken from clang once), defined by a file of #define lines as clang's
 * "<built-in>".  [cpp.predefined]/4: "Any other predefined macro names shall
 * begin with a leading underscore followed by an uppercase letter or a
 * second underscore": [ext.gnu] clang's include linux and unix in GNU modes.
 */
#include <array>
#include <stdio.h>

#include "../cplusplus-internal.h"

namespace cplusplus
{

namespace
{

struct predefined_macro {
    uint64_t variants;
    const char *name, *replacement;
};

constexpr auto predefined_macros = std::to_array<predefined_macro>({
#define PREDEFINED_MACRO(variants, name, replacement)                          \
    {variants, name, replacement},
#include "predefined-macros.inc"
#undef PREDEFINED_MACRO
});

/* the bit of predefined-macros.inc's mode */
unsigned predefined_variant(const implementation_defined_behavior &b)
{
    static constexpr auto editions = std::to_array<standard_edition>(
        {standard_edition::cplusplus_98, standard_edition::cplusplus_11,
         standard_edition::cplusplus_14, standard_edition::cplusplus_17,
         standard_edition::cplusplus_20, standard_edition::cplusplus_23,
         standard_edition::cplusplus_26});
    unsigned e = 0;
    for (unsigned i = 0; i < 7; i++)
        if (b.edition == editions[i])
            e = i;
    bool char8_default = b.edition >= standard_edition::cplusplus_20;
    return ((e * 2 + b.gnu_extensions) * 2 + b.microsoft_extensions) * 2 +
           (b.char8_t_keyword != char8_default);
}

} // namespace

void preprocessor::write_predefined_macros(common::Buffer *out) const
{
    uint64_t bit = UINT64_C(1) << predefined_variant(behavior);
    for (const predefined_macro &m : predefined_macros) {
        if (!(m.variants & bit))
            continue;
        /* clang's -undef keeps the macros the standards name: __cplusplus,
           __STDC__ and __STDC_*, __STDCPP_* (not the __cpp_ feature-test
           macros) */
        if (!options.predefined_macros && strcmp(m.name, "__cplusplus") &&
            strncmp(m.name, "__STDC", 6))
            continue;
        /* [impl.clang] -fms-compatibility (MSVC) drops these */
        if (behavior.microsoft_compatibility &&
            (!strcmp(m.name, "__STDC__") ||
             !strcmp(m.name, "__STRICT_ANSI__") ||
             !strcmp(m.name, "__private_extern__")))
            continue;
        common::buffer_format_append(out, "#define %s %s\n", m.name,
                                     m.replacement);
    }
}

int32_t preprocessor::define_dynamic(const char *name, dynamic_macro dynamic,
                                     bool function_like)
{
    macro_definition m;
    m.name = identifier(name, strlen(name));
    m.dynamic = dynamic;
    m.function_like = function_like;
    m.predefined = true;
    return add_definition(m);
}

/* [cpp.predefined]/1's macros whose replacement depends on where they are
   used, and the operators of [cpp.cond] and [cpp.pragma.op] that act as
   macro names; then the extensions' */
void preprocessor::define_dynamic_macros()
{
    static constexpr struct {
        const char *name;
        dynamic_macro dynamic;
        bool function_like;
    } dynamic[] = {
        {.name = "__FILE__",
         .dynamic = dynamic_macro::file,
         .function_like = false},
        {.name = "__LINE__",
         .dynamic = dynamic_macro::line,
         .function_like = false},
        {.name = "__DATE__",
         .dynamic = dynamic_macro::date,
         .function_like = false},
        {.name = "__TIME__",
         .dynamic = dynamic_macro::time,
         .function_like = false},
        {.name = "_Pragma",
         .dynamic = dynamic_macro::pragma_operator,
         .function_like = false},
        {.name = "__has_include",
         .dynamic = dynamic_macro::has_include,
         .function_like = true},
        {.name = "__has_cpp_attribute",
         .dynamic = dynamic_macro::has_cpp_attribute,
         .function_like = true},
    };
    for (const auto &d : dynamic)
        define_dynamic(d.name, d.dynamic, d.function_like);
    if (behavior.has(extension::gnu_common_predefined_macros))
        gnu_define_dynamic_macros(); /* [ext.gnu] */
    if (behavior.has(extension::clang_feature_checks))
        clang_define_dynamic_macros(); /* [ext.clang] */
    if (behavior.has(extension::microsoft_pragma_operator))
        microsoft_define_dynamic_macros(); /* [ext.microsoft] */
}

/* a string literal of the characters of s, " and \ escaped */
void string_literal_of(const char *s, common::Buffer *out)
{
    common::buffer_append(out, "\"", 1);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            common::buffer_append(out, "\\", 1);
        common::buffer_append(out, s, 1);
    }
    common::buffer_append(out, "\"", 1);
}

/*
 * [cpp.cond]:
 *
 *     has-attribute-expression:
 *         '__has_cpp_attribute (' pp-tokens ')'
 *
 * [cpp.cond]/5: "interpreting the pp-tokens, after macro expansion, as an
 * attribute-token": identifier or attribute-namespace :: identifier
 * ([dcl.attr.grammar]).  [ext.clang] The operand of clang's feature
 * checks too, which also take a string literal.  False (and the
 * diagnostic) if it has neither form.
 */
bool preprocessor::name_is_has_cpp_attribute(const preprocessing_token &t)
{
    /* and [impl.clang] the other attribute checks */
    return spelled_as(files, t, "__has_cpp_attribute") ||
           spelled_as(files, t, "__has_attribute") ||
           spelled_as(files, t, "__has_c_attribute") ||
           spelled_as(files, t, "__has_declspec_attribute");
}

bool preprocessor::feature_operand(const preprocessing_token &name,
                                   owned_buffer &operand, owned_buffer &scope)
{
    preprocessing_token t;
    operand.clear();
    scope.clear();
    if (!read_unexpanded(t) ||
        !is_operator(t, preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
        owned_buffer s;
        files.spelling(name, s.get());
        quoted(diagnostics.issue(diagnostic_id::err_pp_expected_after,
                                 name.location),
               name)
            << "'('";
        return false;
    }
    unsigned depth = 1;
    owned_array<preprocessing_token> inside;
    /* [cpp.cond]/5: __has_cpp_attribute's operand "after macro
       expansion"; [impl.clang] __has_builtin's, __has_feature's, ... as
       written */
    bool expand = name_is_has_cpp_attribute(name);
    for (;;) {
        bool more;
        if (expand)
            more = read_expanded(t);
        else
            more = read_unexpanded(t);
        if (!more || t.kind == preprocessing_token_kind::end_of_file) {
            diagnostics.issue(diagnostic_id::err_pp_expected_after, t.location)
                << "'('"
                << "')'";
            return false;
        }
        if (is_operator(t, preprocessing_op_or_punc::LEFT_PARENTHESIS))
            depth++;
        else if (is_operator(t, preprocessing_op_or_punc::RIGHT_PARENTHESIS) &&
                 --depth == 0)
            break;
        inside.append(t);
    }
    /* identifier, or scope :: identifier (an attribute-token, [dcl.attr]) */
    if (inside.size() == 3 && is_identifier(inside[0]) &&
        is_operator(inside[1], preprocessing_op_or_punc::COLON_COLON) &&
        is_identifier(inside[2])) {
        files.spelling(inside[0], scope.get());
        files.spelling(inside[2], operand.get());
        return true;
    }
    if (inside.size() == 1 &&
        (is_identifier(inside[0]) ||
         inside[0].kind == preprocessing_token_kind::string_literal)) {
        files.spelling(inside[0], operand.get());
        return true;
    }
    source_location at = t.location;
    if (!inside.empty())
        at = inside[0].location;
    diagnostics.issue(diagnostic_id::err_feature_check_malformed, at);
    return false;
}

/* the replacement of a dynamic macro, a single preprocessing token */
bool preprocessor::replace_dynamic(preprocessing_token &name,
                                   const macro_definition &m)
{
    owned_buffer text;
    switch (m.dynamic) {
    case dynamic_macro::line: {
        /* [cpp.predefined]/1: "The presumed line number (within the current
           source file) of the current source line"; [impl.clang] the line
           of the end of the outermost invocation, which is the last token
           read from the source file */
        source_position p =
            files.position(files.first_character(last_file_token));
        common::buffer_format_append(text.get(), "%u", p.line);
        break;
    }
    case dynamic_macro::file: {
        /* [cpp.predefined]/1: "The presumed name of the current source file
           (a character string literal)" */
        source_location at = name.location;
        if (name.expansion)
            at = name.expansion;
        string_literal_of(files.position(at).file_name, text.get());
        break;
    }
    case dynamic_macro::date:
    case dynamic_macro::time:
        /* [cpp.predefined]/1: "The date of translation of the source file",
           "The time of translation" */
        diagnostics.issue(diagnostic_id::warn_pp_date_time, name.location);
        if (m.dynamic == dynamic_macro::date)
            common::buffer_string_append(text.get(), date);
        else
            common::buffer_string_append(text.get(), time_of_day);
        break;
    case dynamic_macro::pragma_operator:
        return pragma_operator(name);
    case dynamic_macro::microsoft_pragma: /* [ext.microsoft] */
        return microsoft_pragma_operator(name);
    case dynamic_macro::has_include:
    case dynamic_macro::has_include_next:
    case dynamic_macro::has_embed:
        /* [cpp.cond]/7: "The identifiers __has_include and
           __has_cpp_attribute shall not appear in any context not mentioned
           in this subclause"; #if's evaluation reads them itself */
        if (in_condition)
            return false;
        quoted(diagnostics.issue(diagnostic_id::err_pp_directive_required,
                                 name.location),
               name);
        name.not_replaceable = true; /* [impl.clang] left as it is */
        return false;
    case dynamic_macro::has_cpp_attribute: {
        /* [cpp.cond]/5: "replaced by a non-zero pp-number matching the form
           of an integer-literal if the implementation supports an attribute
           with the name specified ..., and by 0 otherwise" */
        owned_buffer operand, scope;
        if (!feature_operand(name, operand, scope))
            return true;
        int64_t value =
            cpp_attribute_value(behavior, scope.data(), scope.size(),
                                operand.data(), operand.size());
        /* [impl.clang] a date-like version as a long literal, as Table 18
           writes them; 1 (an attribute with no version) as it is */
        common::buffer_format_append(text.get(), "%lld",
                                     static_cast<long long>(value));
        if (value > 1)
            common::buffer_append(text.get(), "L", 1);
        break;
    }
    default:
        /* the extensions' */
        if (behavior.has(extension::gnu_common_predefined_macros) &&
            gnu_dynamic_macro(m, text)) /* [ext.gnu] */
            break;
        if (behavior.has(extension::clang_feature_checks)) { /* [ext.clang] */
            int done = clang_dynamic_macro(name, m, text);
            if (done == 2)
                return true;
            if (done == 1)
                break;
        }
        return false;
    }
    preprocessing_token t;
    spelled(text.data(), text.size(), &t);
    owned_array<preprocessing_token> result;
    result.append(t);
    finish_replacement(name, result);
    push_tokens(result.data(), result.size(), -1, false);
    return true;
}

/* clang's -dM: "#define NAME replacement" for each macro defined, in the
   order defined */
void preprocessor::write_definitions(common::Buffer *out)
{
    for (int32_t index : definition_order) {
        const macro_definition &m = macros[static_cast<size_t>(index)];
        if (identifiers[m.name].macro != index ||
            m.dynamic != dynamic_macro::none)
            continue;
        size_t n;
        const char *name = identifier_spelling(m.name, &n);
        common::buffer_format_append(out, "#define %.*s", static_cast<int>(n),
                                     name);
        if (m.function_like) {
            common::buffer_append(out, "(", 1);
            for (uint32_t i = 0; i < m.parameter_count; i++) {
                if (i)
                    common::buffer_append(out, ",", 1);
                if (m.variadic && !m.named_variadic &&
                    i + 1 == m.parameter_count) {
                    common::buffer_append(out, "...", 3);
                    break;
                }
                const char *p =
                    identifier_spelling(parameters[m.first_parameter + i], &n);
                common::buffer_append(out, p, n);
                if (m.named_variadic && i + 1 == m.parameter_count)
                    common::buffer_append(out, "...", 3);
            }
            common::buffer_append(out, ")", 1);
        }
        common::buffer_append(out, " ", 1);
        for (uint32_t i = 0; i < m.length; i++) {
            const preprocessing_token &t = elements[m.first_element + i].token;
            if (i && t.after_white_space)
                common::buffer_append(out, " ", 1);
            files.spelling(t, out);
        }
        common::buffer_append(out, "\n", 1);
    }
}

} // namespace cplusplus
