/*
 * rust-options.h: rustc's options, which clang's command line takes for a Rust
 * source.
 *
 * Their own table, since they are another compiler's: a word that no option of
 * clang's fits is looked for here.  How to add a row is said in
 * clang-options.h.
 * Boundary: included by clang.cpp alone.
 */
#ifndef VCC_COMMAND_RUST_OPTIONS_H
#define VCC_COMMAND_RUST_OPTIONS_H

#include "clang-reading.h"
#include "text.h"

namespace command::clang
{

using vroom::RustExternalKind;
using vroom::RustLintLevel;
using vroom::RustOptions;

static constexpr std::array rust_editions = {
    ValueName{"2015", vroom::RustEdition::Rust2015},
    ValueName{"2018", vroom::RustEdition::Rust2018},
    ValueName{"2021", vroom::RustEdition::Rust2021},
    ValueName{"2024", vroom::RustEdition::Rust2024}};

static constexpr std::array rust_crates = {
    ValueName{"bin", vroom::RustCrate::Program},
    ValueName{"lib", vroom::RustCrate::Library},
    ValueName{"proc-macro", vroom::RustCrate::ProceduralMacros}};

static constexpr std::array rust_panics = {ValueName{"unwind", false},
                                           ValueName{"abort", true}};

static constexpr std::array rust_debug_formats = {
    ValueName{"full", vroom::RustDebugFormat::Full},
    ValueName{"shallow", vroom::RustDebugFormat::Shallow},
    ValueName{"none", vroom::RustDebugFormat::None}};

static constexpr std::array rust_broken_pipes = {
    ValueName{"kill", vroom::RustBrokenPipe::Kill},
    ValueName{"error", vroom::RustBrokenPipe::Error},
    ValueName{"inherit", vroom::RustBrokenPipe::Inherit}};

/* rustc's words for a choice of two; the option alone is "on" */
static constexpr std::array switches = {
    ValueName{"on", true},  ValueName{"off", false}, ValueName{"yes", true},
    ValueName{"no", false}, ValueName{"true", true}, ValueName{"false", false},
    ValueName{"y", true},   ValueName{"n", false},   ValueName{"", true}};

template <RustExternalKind Kind>
static void rust_external(Reading &reading, const Argument &argument)
{
    const size_t equals = argument.value.find('=');
    if (equals == argument.value.npos || !equals) {
        reading.value_refuse(argument);
        return;
    }
    const std::string_view value = text_after(argument.value, equals + 1);
    if (Kind == RustExternalKind::Edition &&
        !value_find(rust_editions, value)) {
        reading.value_refuse(argument);
        return;
    }
    reading.rust_externals.push_back(
        {.kind = Kind,
         .crate = text_first(argument.value, equals),
         .value = value});
}

template <vroom::RustRemapKind Kind>
static void rust_remap(Reading &reading, const Argument &argument)
{
    reading.rust_remaps.push_back({.kind = Kind, .value = argument.value});
}

template <RustLintLevel Level>
static void rust_lint(Reading &reading, const Argument &argument)
{
    reading.rust_lints.push_back({.level = Level, .lint = argument.value});
}

static constexpr OptionTable rust_options(
    "-",
    std::to_array<Option<Reading>>({
        Row::equals_or_separate(
            "edition", choice<&R::rust, &RustOptions::edition, rust_editions>,
            "YEAR", "A Rust crate's edition: 2015, 2018, 2021 or 2024")
            .two_dashes(),
        Row::equals_or_separate(
            "crate-type", choice<&R::rust, &RustOptions::crate, rust_crates>,
            "TYPE", "What a Rust crate is: bin, lib or proc-macro")
            .two_dashes(),
        Row::flag("test", set<&R::rust, &RustOptions::tests, true>,
                  "Make a program of a Rust crate's tests")
            .two_dashes(),
        Row::equals_or_separate("cfg", append<&R::rust_conditions>, "SPEC",
                                "Set a condition of a Rust crate's #[cfg]")
            .two_dashes(),
        Row::equals_or_separate("extern", rust_external<RustExternalKind::Path>,
                                "NAME=FILE",
                                "Compile the Rust crate in FILE with this one")
            .two_dashes(),
        Row::equals_or_separate("extern-edition",
                                rust_external<RustExternalKind::Edition>,
                                "NAME=YEAR", "... in that edition")
            .two_dashes(),
        Row::equals_or_separate("extern-cfg",
                                rust_external<RustExternalKind::Condition>,
                                "NAME=SPEC", "... with that condition")
            .two_dashes(),
        Row::equals_or_separate("extern-option",
                                rust_external<RustExternalKind::Option>,
                                "NAME=OPTION",
                                "... with an option of its own: --crate-name=, "
                                "-Coverflow-checks= and the like, or "
                                "--remap-path-prefix=; NAME may be `crate`")
            .two_dashes(),
        Row::equals_or_separate("extern-use",
                                rust_external<RustExternalKind::Use>,
                                "USER=NAME=CRATE",
                                "The crate USER knows CRATE, by the name NAME, "
                                "and only those that this option says")
            .two_dashes(),
        Row::equals_or_separate("extern-env",
                                rust_external<RustExternalKind::Variable>,
                                "NAME=VARIABLE=VALUE",
                                "What env!() has for VARIABLE in the crate")
            .two_dashes(),
        Row::equals_or_separate("remap-path-prefix",
                                rust_remap<vroom::RustRemapKind::Prefix>,
                                "FROM=TO",
                                "Write TO for a Rust crate's paths that begin "
                                "with FROM")
            .two_dashes(),
        Row::equals_or_separate("remap-path-scope",
                                rust_remap<vroom::RustRemapKind::Scope>,
                                "SCOPES",
                                "Where --remap-path-prefix holds: macro, "
                                "diagnostics, object, all, ...")
            .two_dashes(),
        Row::equals_or_separate("allow", rust_lint<RustLintLevel::Allow>,
                                "LINT", "Report nothing of a Rust lint")
            .two_dashes(),
        Row::equals_or_separate("warn", rust_lint<RustLintLevel::Warn>, "LINT",
                                "A Rust lint warns")
            .two_dashes(),
        Row::equals_or_separate("deny", rust_lint<RustLintLevel::Deny>, "LINT",
                                "What a Rust lint finds is an error")
            .two_dashes(),
        Row::equals_or_separate("forbid", rust_lint<RustLintLevel::Forbid>,
                                "LINT", "... whatever an attribute says")
            .two_dashes(),
        Row::equals_or_separate(
            "force-warn", rust_lint<RustLintLevel::ForceWarn>, "LINT",
            "A Rust lint warns, whatever else is said of it")
            .two_dashes(),
        Row::equals_or_separate("cap-lints", rust_lint<RustLintLevel::Highest>,
                                "LEVEL", "The highest level of any Rust lint")
            .two_dashes(),
        one_of<&R::rust, &RustOptions::panic_aborts, rust_panics>(
            "Cpanic", "WHAT", "What a Rust panic does"),
        Row::equals_or_alone(
            "Coverflow-checks",
            choice<&R::rust, &RustOptions::overflow_checks, switches>, "on|off",
            "Overflow panics in Rust"),
        Row::equals_or_alone(
            "Cdebug-assertions",
            choice<&R::rust, &RustOptions::debug_assertions, switches>,
            "on|off", "Rust's debug_assert! is there"),
        Row::equals_or_alone(
            "Zcontract-checks",
            choice<&R::rust, &RustOptions::contract_checks, switches>, "yes|no",
            "Check the contracts of Rust functions"),
        Row::equals_or_alone(
            "Zub-checks",
            choice<&R::rust, &RustOptions::unsafe_checks, switches>, "yes|no",
            "Check what Rust's unsafe functions ask for"),
        one_of<&R::rust, &RustOptions::debug_format, rust_debug_formats>(
            "Zfmt-debug", "HOW", "What Rust's {:?} writes"),
        one_of<&R::rust, &RustOptions::broken_pipe, rust_broken_pipes>(
            "Zon-broken-pipe", "WHAT", "What a Rust program does at SIGPIPE"),
        Row::equals("Zlibrary-image",
                    text<&R::rust, &RustOptions::library_image>, "FILE",
                    "Keep Rust's library in FILE as it was read, for the next "
                    "compilation"),
        Row::equals("Zlibrary-object",
                    text<&R::rust, &RustOptions::library_object>, "FILE",
                    "Link with Rust's library in FILE, which -Zbuild-library "
                    "has made, instead of compiling it"),
        Row::flag("Zbuild-library",
                  set<&R::rust, &RustOptions::builds_library, true>,
                  "Compile Rust's library for -Zlibrary-object="),
        Row::equals("Zcrate-attr", append<&R::rust_attributes>, "ATTRIBUTE",
                    "Give a Rust crate #![ATTRIBUTE]"),
    }));

} // namespace command::clang
#endif
