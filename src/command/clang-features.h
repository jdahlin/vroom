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
using vroom::CodegenRequest;
using vroom::CxxOptions;

/* ---- the language ---- */

static void exceptions(Reading &reading, const Argument &argument)
{
    reading.c.exceptions = argument.on;
    reading.cxx.exceptions = argument.on;
}

static void microsoft_extensions(Reading &reading, const Argument &argument)
{
    reading.c.microsoft_extensions = argument.on;
    reading.cxx.microsoft_extensions = argument.on;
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
        Row::toggle("char8_t", toggle<&R::cxx, &CxxOptions::char8_type>),
        Row::toggle("ms-extensions", microsoft_extensions,
                    "Microsoft's extensions"),
        Row::equals("template-depth",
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
