/*
 * clang-features.h: the -f options of the clang and gcc command line.
 *
 * Their own table, since they are their own language: a feature has a name, and
 * -fNAME, -fno-NAME and -fNAME=VALUE say what of it.  A row has the name alone;
 * the table adds the rest.  How to add a row is said in clang-options.h.
 * Boundary: a word that begins with -f is looked for here and nowhere else.
 * Included by clang.cpp alone.
 */
#ifndef VCC_COMMAND_CLANG_FEATURES_H
#define VCC_COMMAND_CLANG_FEATURES_H

#include "clang-reading.h"

namespace command::clang
{

using vroom::Action;
using vroom::CFamilyOptions;
using vroom::CodegenRequest;
using vroom::COptions;
using vroom::CxxOptions;
using vroom::PrecompiledHeader;

/* ---- the language ---- */

static void exceptions(Reading &reading, const Argument &argument)
{
    reading.c.exceptions = argument.on;
    reading.cxx.exceptions = argument.on;
}

static void flexible_arrays(Reading &reading, const Argument &argument)
{
    uint8_t strictness = 3;
    if (!argument.value.empty() &&
        (!number_parse(argument.value, strictness) || strictness > 3)) {
        reading.value_refuse(argument);
        return;
    }
    reading.family.flexible_array_strictness = strictness;
}

static void address_field_padding(Reading &reading, const Argument &argument)
{
    uint32_t level = 0;
    if (!number_parse(argument.value, level))
        reading.value_refuse(argument);
    reading.cxx.address_field_padding = level != 0;
}

/* OLD=NEW */
static void shown_prefix(Reading &reading, const Argument &argument)
{
    const size_t equals = argument.value.find('=');
    if (equals == argument.value.npos) {
        reading.value_refuse(argument);
        return;
    }
    reading.shown_prefixes.push_back(
        {.from = text_first(argument.value, equals),
         .to = text_after(argument.value, equals + 1)});
}

/* ---- code generation ---- */

static constexpr std::array visibilities = {
    ValueName{"default", vroom::Visibility::Default},
    ValueName{"hidden", vroom::Visibility::Hidden},
    ValueName{"internal", vroom::Visibility::Hidden},
    ValueName{"protected", vroom::Visibility::Protected}};

template <vroom::Relocation On>
static void relocation(Reading &reading, const Argument &argument)
{
    reading.codegen.relocation = argument.on ? On : vroom::Relocation::Static;
}

static void signed_overflow(Reading &reading, const Argument &argument)
{
    reading.codegen.signed_overflow = argument.on
                                          ? vroom::SignedOverflow::Wraps
                                          : vroom::SignedOverflow::Undefined;
}

/* ---- the table ---- */

static constexpr OptionTable features(
    "-f",
    std::to_array<Option<Reading>>({
        Row::flag("syntax-only", stop_after<Action::Check>,
                  "Check the source, write nothing"),
        Row::toggle("exceptions", exceptions, "Exceptions"),
        Row::toggle("cxx-exceptions", toggle<&R::cxx, &CxxOptions::exceptions>),
        Row::toggle("rtti", toggle<&R::cxx, &CxxOptions::rtti>,
                    "Run-time type information"),
        Row::flag("ignore-exceptions",
                  set<&R::cxx, &CxxOptions::handlers_ignored, true>,
                  "Take try and throw, make no handler"),
        Row::toggle("async-exceptions",
                    toggle<&R::cxx, &CxxOptions::asynchronous_exceptions>),
        Row::toggle("char8_t", toggle<&R::cxx, &CxxOptions::char8_type>),
        Row::toggle("aligned-new", toggle<&R::cxx, &CxxOptions::aligned_new>),
        Row::toggle("operator-names",
                    toggle<&R::cxx, &CxxOptions::operator_names>),
        Row::flag("enable-matrix",
                  set<&R::cxx, &CxxOptions::matrix_types, true>),
        Row::toggle(
            "check-uninstantiated-templates",
            toggle<&R::cxx, &CxxOptions::uninstantiated_templates_checked>,
            "Analyse templates that nothing uses"),
        Row::equals("sanitize-address-field-padding", address_field_padding),
        Row::toggle("signed-char",
                    toggle<&R::family, &CFamilyOptions::signed_char>,
                    "char is signed"),
        Row::toggle("unsigned-char",
                    toggle_opposite<&R::family, &CFamilyOptions::signed_char>,
                    "char is unsigned"),
        Row::toggle("short-wchar",
                    toggle<&R::family, &CFamilyOptions::short_wchar>,
                    "wchar_t has 16 bits"),
        Row::toggle("trigraphs", toggle<&R::family, &CFamilyOptions::trigraphs>,
                    "Trigraphs"),
        Row::toggle("dollars-in-identifiers",
                    toggle<&R::family, &CFamilyOptions::dollar_in_identifiers>),
        Row::toggle("blocks", toggle<&R::family, &CFamilyOptions::blocks>),
        Row::toggle("declspec", toggle<&R::family, &CFamilyOptions::declspec>),
        Row::toggle("ms-extensions",
                    toggle<&R::family, &CFamilyOptions::microsoft_extensions>,
                    "Microsoft's extensions"),
        Row::toggle(
            "ms-compatibility",
            toggle<&R::family, &CFamilyOptions::microsoft_compatibility>),
        Row::toggle("ms-anonymous-structs",
                    toggle<&R::c, &COptions::anonymous_tagged_records>),
        Row::toggle("gnu89-inline", toggle<&R::c, &COptions::gnu_inline>,
                    "inline as in GNU C89"),
        Row::equals_or_alone(
            "strict-flex-arrays", flexible_arrays, "N",
            "Which last arrays have no known bound: 0 (any) to 3"),
        Row::equals("macro-prefix-map", shown_prefix, "OLD=NEW",
                    "Show paths in OLD as in NEW in __FILE__"),
        Row::flag(
            "pch-validate-input-files-content",
            set<&R::precompiled, &PrecompiledHeader::contents_compared, true>),
        Row::flag("no-validate-pch",
                  set<&R::precompiled, &PrecompiledHeader::validated, false>),
        /* how clang shares the work of a precompiled header with an object of
           its own; the result is the same without */
        Row::toggle("pch-codegen", nullptr),
        Row::toggle("pch-debuginfo", nullptr),
        Row::toggle("pch-instantiate-templates", nullptr),
        Row::toggle("pch-timestamp", nullptr),
        Row::equals("template-depth",
                    number<&R::cxx, &CxxOptions::template_depth>),
        Row::joined("template-depth-",
                    number<&R::cxx, &CxxOptions::template_depth>),
        Row::equals("constexpr-depth",
                    number<&R::cxx, &CxxOptions::constexpr_depth>),
        Row::equals("constexpr-steps",
                    number<&R::cxx, &CxxOptions::constexpr_steps>),
        Row::toggle("pic", relocation<vroom::Relocation::PositionIndependent>,
                    "Code for a shared library"),
        Row::toggle("PIC", relocation<vroom::Relocation::PositionIndependent>),
        Row::toggle(
            "pie",
            relocation<vroom::Relocation::PositionIndependentExecutable>),
        Row::toggle(
            "PIE",
            relocation<vroom::Relocation::PositionIndependentExecutable>),
        Row::toggle("wrapv", signed_overflow, "Signed overflow wraps"),
        one_of<&R::codegen, &CodegenRequest::visibility, visibilities>(
            "visibility", "KIND", "Which symbols a shared library shows"),
        Row::toggle(
            "omit-frame-pointer",
            toggle_opposite<&R::codegen, &CodegenRequest::frame_pointer>),
        Row::toggle("asynchronous-unwind-tables",
                    toggle<&R::codegen, &CodegenRequest::unwind_tables>),
        Row::toggle("unwind-tables",
                    toggle<&R::codegen, &CodegenRequest::unwind_tables>),
        /* (clang has no -fno-freestanding) */
        Row::flag("freestanding",
                  set<&R::codegen, &CodegenRequest::freestanding, true>,
                  "There may be no C library"),
        Row::flag("hosted",
                  set<&R::codegen, &CodegenRequest::freestanding, false>),
        Row::toggle("function-sections",
                    toggle<&R::codegen, &CodegenRequest::function_sections>),
        Row::toggle("data-sections",
                    toggle<&R::codegen, &CodegenRequest::data_sections>),
        Row::equals(
            "error-limit",
            number<&R::diagnostics, &vroom::DiagnosticOptions::error_limit>,
            "N", "Stop after N errors; 0: never"),
    }));

} // namespace command::clang
#endif
