/*
 * rustc-options.h: rustc's options, one row each.
 *
 * Three tables: rustc's own, those behind -C and those behind -Z.  A word of -C
 * or -Z is looked for with that in front, however the two were written.
 * An option without an effect is one that is so anyway, or that only LLVM or
 * rustc's own ways could do; what would change the program and cannot be done is
 * refused.
 * Boundary: included by rustc.cpp alone.
 */
#ifndef VCC_COMMAND_RUSTC_OPTIONS_H
#define VCC_COMMAND_RUSTC_OPTIONS_H

#include "rust-values.h"
#include "rustc-reading.h"
#include "text.h"

namespace command::rustc
{

using vroom::RustLintLevel;
using vroom::RustOptions;

static constexpr std::array optimization_levels = {
    ValueName{"0", vroom::OptimizationLevel::O0},
    ValueName{"1", vroom::OptimizationLevel::O1},
    ValueName{"2", vroom::OptimizationLevel::O2},
    ValueName{"3", vroom::OptimizationLevel::O3},
    ValueName{"s", vroom::OptimizationLevel::Size},
    ValueName{"z", vroom::OptimizationLevel::MinimumSize}};

static constexpr std::array debug_levels = {
    ValueName{"0", vroom::DebugInfo::None},
    ValueName{"none", vroom::DebugInfo::None},
    ValueName{"line-directives-only", vroom::DebugInfo::LineTables},
    ValueName{"line-tables-only", vroom::DebugInfo::LineTables},
    ValueName{"1", vroom::DebugInfo::LineTables},
    ValueName{"limited", vroom::DebugInfo::LineTables},
    ValueName{"2", vroom::DebugInfo::Full},
    ValueName{"full", vroom::DebugInfo::Full}};

static constexpr std::array stripped_parts = {
    ValueName{"none", vroom::Stripped::Nothing},
    ValueName{"debuginfo", vroom::Stripped::DebugInfo},
    ValueName{"symbols", vroom::Stripped::AllSymbols}};

static constexpr std::array relocation_models = {
    ValueName{"static", vroom::Relocation::Static},
    ValueName{"pic", vroom::Relocation::PositionIndependent},
    ValueName{"pie", vroom::Relocation::PositionIndependentExecutable}};

static constexpr std::array code_models = {
    ValueName{"tiny", vroom::CodeModel::Tiny},
    ValueName{"small", vroom::CodeModel::Small},
    ValueName{"kernel", vroom::CodeModel::Kernel},
    ValueName{"medium", vroom::CodeModel::Medium},
    ValueName{"large", vroom::CodeModel::Large}};

static constexpr std::array crate_types = {
    ValueName{"bin", CrateType::Program},
    ValueName{"lib", CrateType::Library},
    ValueName{"rlib", CrateType::Library},
    ValueName{"proc-macro", CrateType::ProceduralMacros},
    ValueName{"dylib", CrateType::DynamicLibrary},
    ValueName{"cdylib", CrateType::DynamicLibrary},
    ValueName{"staticlib", CrateType::StaticLibrary}};

static constexpr std::array questions = {
    ValueName{"file-names", Question::FileNames},
    ValueName{"crate-name", Question::CrateName},
    ValueName{"sysroot", Question::Sysroot},
    ValueName{"target-libdir", Question::TargetLibraries},
    ValueName{"host-tuple", Question::HostTriple},
    ValueName{"target-list", Question::Targets},
    ValueName{"cfg", Question::Conditions},
    ValueName{"split-debuginfo", Question::SplitDebugInformation},
    ValueName{"native-static-libs", Question::NativeLibraries}};

static void types_add(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (!rest.empty()) {
        const CrateType *type = value_find(crate_types, text_cut(rest, ','));
        if (!type) {
            reading.value_refuse(argument);
            return;
        }
        reading.rustc.types.push_back(*type);
    }
}

template <Question Asked>
static void ask(Reading &reading, const Argument & /*argument*/)
{
    reading.rustc.questions.push_back(Asked);
}

static void print(Reading &reading, const Argument &argument)
{
    const Question *question = value_find(questions, argument.value);
    if (question)
        reading.rustc.questions.push_back(*question);
    else
        reading.value_refuse(argument);
}

/* --emit=KIND[=FILE],... */
static void emit(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    reading.emits = true;
    while (!rest.empty()) {
        std::string_view path = text_cut(rest, ',');
        const std::string_view kind = text_cut(path, '=');
        const Emitted asked = {.is_on = true, .path = path};
        if (kind == "link")
            reading.program = asked;
        else if (kind == "metadata")
            reading.metadata = asked;
        else if (kind == "dep-info")
            reading.dependencies = asked;
        else if (kind == "llvm-ir" || kind == "llvm-bc" || kind == "mir" ||
                 kind == "asm" || kind == "obj")
            reading.unwritten = kind;
        else
            reading.value_refuse(argument);
    }
}

/* [priv:,noprelude:]NAME[=FILE] */
static void use_add(Reading &reading, const Argument &argument)
{
    std::string_view path = argument.value;
    std::string_view name = text_cut(path, '=');
    if (const size_t end = name.rfind(':'); end != name.npos)
        name = text_after(name, end + 1);
    if (name.empty())
        reading.value_refuse(argument);
    else
        reading.uses.push_back({.name = name, .path = path});
}

/* -L [KIND=]DIRECTORY: only the linker's matter, a crate is named by its file */
static void directory_add(Reading &reading, const Argument &argument)
{
    std::string_view path = argument.value;
    if (path.starts_with("dependency=") || path.starts_with("crate="))
        return;
    for (const std::string_view kind : {"native=", "framework=", "all="})
        if (path.starts_with(kind))
            path = text_after(path, kind.size());
    reading.link_words.push_back(
        reading.invocation.storage.text_join({"-L", path}));
}

/* -l [KIND[:MODIFIERS]=]NAME[:RENAMED] */
static void library_add(Reading &reading, const Argument &argument)
{
    std::string_view name = argument.value;
    if (const size_t end = name.find('='); end != name.npos)
        name = text_after(name, end + 1);
    name = text_cut(name, ':');
    if (name.empty())
        reading.value_refuse(argument);
    else
        reading.link_words.push_back(
            reading.invocation.storage.text_join({"-l", name}));
}

template <RustLintLevel Level>
static void lint(Reading &reading, const Argument &argument)
{
    reading.lints.push_back({.level = Level, .lint = argument.value});
    if (Level == RustLintLevel::Highest)
        reading.rustc.is_foreign = argument.value == "allow";
}

template <vroom::RustRemapKind Kind>
static void remap(Reading &reading, const Argument &argument)
{
    reading.remaps.push_back({.kind = Kind, .value = argument.value});
}

static void error_format(Reading &reading, const Argument &argument)
{
    if (argument.value == "json")
        reading.rustc.json.is_on = true;
    else if (argument.value == "short")
        reading.command.presentation.source_lines = false;
    else if (argument.value != "human" && argument.value != "human-unicode")
        reading.value_refuse(argument);
}

/* what cargo wants to be told of; the rest rustc says beside it */
static void json(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (!rest.empty()) {
        const std::string_view one = text_cut(rest, ',');
        if (one == "artifacts")
            reading.rustc.json.artifacts = true;
        else if (one == "diagnostic-rendered-ansi")
            reading.rustc.json.rendered_in_color = true;
        else if (one == "diagnostic-short")
            reading.rustc.json.rendered_short = true;
    }
}

static constexpr std::array colors = {
    ValueName{"auto", ColorChoice::ByTerminal},
    ValueName{"always", ColorChoice::Always},
    ValueName{"never", ColorChoice::Never}};

static void color(Reading &reading, const Argument &argument)
{
    const ColorChoice *choice = value_find(colors, argument.value);
    if (choice)
        reading.command.presentation.color = *choice;
    else
        reading.value_refuse(argument);
}

/* +NAME,-NAME: as clang has them, but for how the program is linked */
static void features_add(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (!rest.empty()) {
        const std::string_view one = text_cut(rest, ',');
        if (one == "+crt-static" || one == "-crt-static")
            reading.links_statically = one.starts_with('+');
        else
            reading.features.push_back(one);
    }
}

/* a word of the C compiler that rustc links with */
static void link_word_add(Reading &reading, std::string_view word)
{
    if (!word.starts_with("-Wl,")) {
        reading.link_arguments.push_back(word);
        return;
    }
    word = text_after(word, 4);
    while (!word.empty())
        reading.link_arguments.push_back(text_cut(word, ','));
}
static void link_argument(Reading &reading, const Argument &argument)
{
    link_word_add(reading, argument.value);
}
static void link_arguments(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (!rest.empty())
        if (const std::string_view word = text_cut(rest, ' '); !word.empty())
            link_word_add(reading, word);
}

static constexpr OptionTable options(
    "-",
    std::to_array<Option<Reading>>({
        Row::equals_or_separate(
            "edition", choice<&R::rust, &RustOptions::edition, rust_editions>,
            "YEAR", "The crate's edition: 2015, 2018, 2021 or 2024")
            .two_dashes(),
        Row::equals_or_separate("crate-type", types_add, "TYPE",
                                "bin, lib, rlib or proc-macro")
            .two_dashes(),
        Row::equals_or_separate(
            "crate-name",
            [](Reading &reading, const Argument &argument) {
                reading.rustc.crate.name = argument.value;
            },
            "NAME", "The crate's name")
            .two_dashes(),
        Row::flag("test", set<&R::rust, &RustOptions::tests, true>,
                  "Make a program of the crate's tests")
            .two_dashes(),
        Row::equals_or_separate("cfg", append<&R::conditions>, "SPEC",
                                "Set a condition of #[cfg]")
            .two_dashes(),
        /* (unexpected_cfgs is a lint that vroom has not) */
        Row::equals_or_separate("check-cfg", nullptr).two_dashes(),
        Row::equals_or_separate("extern", use_add, "NAME[=FILE]",
                                "The crate uses that of FILE, as NAME")
            .two_dashes(),
        Row::joined_or_separate("L", directory_add, "[KIND=]DIR",
                                "Look for native libraries in DIR"),
        Row::joined_or_separate("l", library_add, "[KIND=]NAME",
                                "Link with that native library"),
        Row::equals_or_separate("emit", emit, "KIND[=FILE]",
                                "What to write: link, metadata, dep-info")
            .two_dashes(),
        Row::equals_or_separate("print", print, "WHAT",
                                "Answer that, and compile nothing")
            .two_dashes(),
        Row::separate("o", text<&R::output>, "FILE", "Write to FILE"),
        Row::equals_or_separate("out-dir", text<&R::output_directory>, "DIR",
                                "Write to files in DIR")
            .two_dashes(),
        Row::equals_or_separate("sysroot", text<&R::sysroot>, "DIR",
                                "Where Rust's library is, with its sources")
            .two_dashes(),
        Row::equals_or_separate("target", text<&R::triple>, "TRIPLE",
                                "What to compile for")
            .two_dashes(),
        Row::flag("O",
                  set<&R::settings, &vroom::CodegenSettings::level,
                      vroom::OptimizationLevel::O3>,
                  "-C opt-level=3"),
        Row::flag(
            "g",
            set<&R::debug, &vroom::DebugOptions::level, vroom::DebugInfo::Full>,
            "-C debuginfo=2"),
        Row::flag("V", ask<Question::Version>, "The version"),
        Row::flag("version", ask<Question::Version>).two_dashes(),
        Row::flag("vV", ask<Question::VerboseVersion>, "All of the version"),
        Row::flag("Vv", ask<Question::VerboseVersion>),
        Row::flag("v", set<&R::verbose, true>, "Say more"),
        Row::flag("verbose", set<&R::verbose, true>).two_dashes(),
        Row::flag("h", ask<Question::Help>),
        Row::flag("help", ask<Question::Help>, "This text").two_dashes(),
        Row::joined_or_separate("A", lint<RustLintLevel::Allow>, "LINT",
                                "Report nothing of a lint"),
        Row::equals_or_separate("allow", lint<RustLintLevel::Allow>)
            .two_dashes(),
        Row::joined_or_separate("W", lint<RustLintLevel::Warn>, "LINT",
                                "A lint warns"),
        Row::equals_or_separate("warn", lint<RustLintLevel::Warn>).two_dashes(),
        Row::joined_or_separate("D", lint<RustLintLevel::Deny>, "LINT",
                                "What a lint finds is an error"),
        Row::equals_or_separate("deny", lint<RustLintLevel::Deny>).two_dashes(),
        Row::joined_or_separate("F", lint<RustLintLevel::Forbid>, "LINT",
                                "... whatever an attribute says"),
        Row::equals_or_separate("forbid", lint<RustLintLevel::Forbid>)
            .two_dashes(),
        Row::equals_or_separate("force-warn", lint<RustLintLevel::ForceWarn>,
                                "LINT", "A lint warns, whatever else is said")
            .two_dashes(),
        Row::equals_or_separate("cap-lints", lint<RustLintLevel::Highest>,
                                "LEVEL", "The highest level of any lint")
            .two_dashes(),
        Row::equals_or_separate("error-format", error_format, "HOW",
                                "human, short or json")
            .two_dashes(),
        Row::equals_or_separate("json", json, "WHAT",
                                "What JSON messages have beside the rest")
            .two_dashes(),
        Row::equals_or_separate("color", color, "WHEN", "auto, always or never")
            .two_dashes(),
        Row::equals_or_separate("diagnostic-width", nullptr).two_dashes(),
        Row::equals_or_separate("remap-path-prefix",
                                remap<vroom::RustRemapKind::Prefix>, "FROM=TO",
                                "Write TO for paths that begin with FROM")
            .two_dashes(),
        Row::equals_or_separate("remap-path-scope",
                                remap<vroom::RustRemapKind::Scope>, "SCOPES",
                                "Where --remap-path-prefix holds")
            .two_dashes(),
    }));

/* the program's own, or passed on to the crate's record */
static constexpr OptionTable codegen_options(
    "-C",
    std::to_array<Option<Reading>>({
        one_of<&R::settings, &vroom::CodegenSettings::level,
               optimization_levels>("opt-level", "LEVEL", "Optimize"),
        one_of<&R::debug, &vroom::DebugOptions::level, debug_levels>(
            "debuginfo", "LEVEL", "Debug information"),
        one_of<&R::rust, &RustOptions::panic_aborts, rust_panics>(
            "panic", "WHAT", "What a panic does"),
        Row::equals_or_alone(
            "overflow-checks",
            choice<&R::rust, &RustOptions::overflow_checks, switches>, "on|off",
            "Arithmetic that overflows panics"),
        Row::equals_or_alone(
            "debug-assertions",
            choice<&R::rust, &RustOptions::debug_assertions, switches>,
            "on|off", "debug_assert! is there"),
        Row::equals("metadata", text<&R::metadata_hash>, "HASH",
                    "Tells crates of one name apart"),
        Row::equals("extra-filename", text<&R::extra_name>, "TEXT",
                    "Behind the crate's name in the names of files"),
        Row::equals("target-cpu", text<&R::target, &vroom::Target::cpu>, "CPU",
                    "Use what CPU has"),
        Row::equals("target-feature", features_add, "+NAME,-NAME",
                    "Use, or do not, what a CPU has"),
        one_of<&R::link, &vroom::LinkOptions::stripped, stripped_parts>(
            "strip", "WHAT", "Leave symbols out"),
        one_of<&R::codegen, &vroom::CodegenRequest::relocation,
               relocation_models>("relocation-model", "HOW"),
        one_of<&R::settings, &vroom::CodegenSettings::code_model, code_models>(
            "code-model", "SIZE"),
        Row::equals_or_alone(
            "force-frame-pointers",
            choice<&R::codegen, &vroom::CodegenRequest::frame_pointer,
                   switches>),
        Row::equals("link-arg", link_argument, "WORD", "A word for the linker"),
        Row::equals("link-args", link_arguments, "WORDS"),
        Row::equals("incremental", text<&R::incremental>, "DIR",
                    "Keep the crates that are used in DIR as they were read, "
                    "for the next compilation"),
        /* without an effect: vroom links itself and has one unit */
        Row::equals("codegen-units", nullptr),
        Row::equals_or_alone("embed-bitcode", nullptr),
        Row::equals_or_alone("lto", nullptr),
        Row::equals("linker", nullptr),
        Row::equals("linker-flavor", nullptr),
        Row::equals_or_alone("link-self-contained", nullptr),
        Row::equals_or_alone("link-dead-code", nullptr),
        Row::equals_or_alone("prefer-dynamic", nullptr),
        Row::equals("split-debuginfo", nullptr),
        Row::equals("dwarf-version", nullptr),
        Row::equals("symbol-mangling-version", nullptr),
        Row::equals_or_alone("force-unwind-tables", nullptr),
        Row::equals_or_alone("save-temps", nullptr),
        Row::equals_or_alone("linker-plugin-lto", nullptr),
        Row::equals("llvm-args", nullptr),
        Row::equals("collapse-macro-debuginfo", nullptr),
    }));

/* vroom's own are among them */
static constexpr OptionTable unstable_options(
    "-Z",
    std::to_array<Option<Reading>>({
        Row::equals("library-image",
                    text<&R::rust, &RustOptions::library_image>, "FILE",
                    "Keep Rust's library in FILE as it was read, for the next "
                    "compilation"),
        Row::equals("library-object",
                    text<&R::rust, &RustOptions::library_object>, "FILE",
                    "Link with Rust's library in FILE, which -Zbuild-library "
                    "has made, instead of compiling it"),
        Row::flag(
            "build-library",
            set<&R::rust, &RustOptions::part, vroom::RustPart::StandardLibrary>,
            "Compile Rust's library for -Zlibrary-object="),
        Row::flag("no-library", set<&R::leaves_library_out, true>,
                  "Compile without Rust's library, with the small part of it "
                  "that the front end has itself"),
        Row::equals_or_alone(
            "contract-checks",
            choice<&R::rust, &RustOptions::contract_checks, switches>),
        Row::equals_or_alone(
            "ub-checks",
            choice<&R::rust, &RustOptions::unsafe_checks, switches>),
        one_of<&R::rust, &RustOptions::debug_format, rust_debug_formats>(
            "fmt-debug"),
        one_of<&R::rust, &RustOptions::broken_pipe, rust_broken_pipes>(
            "on-broken-pipe"),
        Row::equals("crate-attr", append<&R::attributes>),
        Row::flag("unstable-options", nullptr),
        Row::equals_or_alone("binary-dep-depinfo", nullptr),
        Row::equals("threads", nullptr),
    }));

} // namespace command::rustc
#endif
