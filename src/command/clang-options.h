/*
 * clang-options.h: every option of the clang and gcc command line.
 *
 * To add one: add its row to `options`.  A row that only stores something uses
 * toggle, set, text or append (clang-reading.h) or number; one whose value is
 * an enumeration's gets a table of ValueName and one_of; one that has to look
 * further gets a function above the table.  What clang refuses is refused in
 * clang's words.  The linker's options, behind -Wl, are in
 * gnu-linker-options.cpp.
 * Boundary: included by clang.cpp alone, which reads the words by it and can
 * so ask for an option by options.id("-MF") while it is compiled.
 */
#ifndef VCC_COMMAND_CLANG_OPTIONS_H
#define VCC_COMMAND_CLANG_OPTIONS_H

#include "clang-reading.h"
#include "text.h"

namespace command::clang
{

using vroom::Action;
using vroom::CodegenRequest;
using vroom::COptions;
using vroom::CxxOptions;
using vroom::IncludeKind;
using vroom::LinkInputKind;
using vroom::LinkOutput;
using vroom::MacroActionKind;
using vroom::OutputOptions;
using vroom::PreprocessorOptions;
using vroom::Severity;
using vroom::ToolchainRequest;
using R = Reading;
using Row = OptionRow<Reading>;

/* ---- values ---- */

static void value_refuse(Reading &reading, const Argument &argument)
{
    reading.report(
        Severity::Error, "err_drv_invalid_value",
        {"invalid value '", argument.value, "' in '", argument.word, "'"});
}

/* the value is a number */
template <auto Group, auto Field>
static void number(Reading &reading, const Argument &argument)
{
    if (!number_parse(argument.value, (reading.*Group).*Field))
        value_refuse(reading, argument);
}

/* the value is one of `Names` */
template <auto Group, auto Field, const auto &Names>
static void choice(Reading &reading, const Argument &argument)
{
    const auto *value = value_find(Names, argument.value);
    if (!value) {
        value_refuse(reading, argument);
        return;
    }
    (reading.*Group).*Field = *value;
}

/* the row of an option whose value is one of `Names` */
template <auto Group, auto Field, const auto &Names>
static consteval Option<Reading> one_of(std::string_view name,
                                        std::string_view value = {},
                                        std::string_view help = {})
{
    return {.name = name,
            .form = Form::Joined,
            .apply = choice<Group, Field, Names>,
            .value = value,
            .help = help,
            .choices = {.names = names_of<Names>.data(),
                        .count = names_of<Names>.size()}};
}

static constexpr std::array visibilities = {
    ValueName{"default", vroom::Visibility::Default},
    ValueName{"hidden", vroom::Visibility::Hidden},
    ValueName{"internal", vroom::Visibility::Hidden},
    ValueName{"protected", vroom::Visibility::Protected}};

static constexpr std::array cxx_libraries = {
    ValueName{"libc++", vroom::CxxLibrary::Libcxx},
    ValueName{"libstdc++", vroom::CxxLibrary::Libstdcxx}};

/* ---- what the command does ---- */

/* of several, the one that stops first holds (clang) */
template <Action Stop>
static void stop_after(Reading &reading, const Argument & /*argument*/)
{
    reading.action = std::min(reading.action, Stop);
}

template <Question Asked>
static void ask(Reading &reading, const Argument & /*argument*/)
{
    reading.command.question = Asked;
}

template <bool Run>
static void show_jobs(Reading &reading, const Argument & /*argument*/)
{
    reading.command.print_jobs = true;
    reading.command.run_jobs = reading.command.run_jobs && Run;
}

static constexpr std::array languages = {
    ValueName{"none", InputLanguage::BySuffix},
    ValueName{"c", InputLanguage::C},
    ValueName{"c++", InputLanguage::Cxx},
    ValueName{"rust", InputLanguage::Rust},
    ValueName{"assembler", InputLanguage::Assembler},
    ValueName{"assembler-with-cpp", InputLanguage::AssemblerWithPreprocessor}};

static void language(Reading &reading, const Argument &argument)
{
    const InputLanguage *value = value_find(languages, argument.value);
    if (!value) {
        reading.report(Severity::Error, "err_drv_unknown_language",
                       {"language not recognized: '", argument.value, "'"});
        return;
    }
    reading.language = *value;
}

/* ---- the language ---- */

static constexpr std::array c_standards = {
    ValueName{"c89", vroom::CStandard::C89},
    ValueName{"c90", vroom::CStandard::C89},
    ValueName{"c99", vroom::CStandard::C99},
    ValueName{"c11", vroom::CStandard::C11},
    ValueName{"c17", vroom::CStandard::C17},
    ValueName{"c18", vroom::CStandard::C17},
    ValueName{"c23", vroom::CStandard::C23},
    ValueName{"c2x", vroom::CStandard::C23},
    ValueName{"c2y", vroom::CStandard::C2y},
    ValueName{"gnu89", vroom::CStandard::C89},
    ValueName{"gnu90", vroom::CStandard::C89},
    ValueName{"gnu99", vroom::CStandard::C99},
    ValueName{"gnu11", vroom::CStandard::C11},
    ValueName{"gnu17", vroom::CStandard::C17},
    ValueName{"gnu18", vroom::CStandard::C17},
    ValueName{"gnu23", vroom::CStandard::C23},
    ValueName{"gnu2x", vroom::CStandard::C23},
    ValueName{"gnu2y", vroom::CStandard::C2y}};

/* (behind "c++" or "gnu++") */
static constexpr std::array cxx_standards = {
    ValueName{"98", vroom::CxxStandard::Cxx98},
    ValueName{"03", vroom::CxxStandard::Cxx98},
    ValueName{"11", vroom::CxxStandard::Cxx11},
    ValueName{"0x", vroom::CxxStandard::Cxx11},
    ValueName{"14", vroom::CxxStandard::Cxx14},
    ValueName{"1y", vroom::CxxStandard::Cxx14},
    ValueName{"17", vroom::CxxStandard::Cxx17},
    ValueName{"1z", vroom::CxxStandard::Cxx17},
    ValueName{"20", vroom::CxxStandard::Cxx20},
    ValueName{"2a", vroom::CxxStandard::Cxx20},
    ValueName{"23", vroom::CxxStandard::Cxx23},
    ValueName{"2b", vroom::CxxStandard::Cxx23},
    ValueName{"26", vroom::CxxStandard::Cxx26},
    ValueName{"2c", vroom::CxxStandard::Cxx26}};

static void standard(Reading &reading, const Argument &argument)
{
    const bool gnu = argument.value.starts_with("gnu");
    const size_t plus = argument.value.find("++");
    if (plus != argument.value.npos) {
        const auto *value =
            value_find(cxx_standards, text_after(argument.value, plus + 2));
        const std::string_view family = text_first(argument.value, plus);
        if (!value || (family != "c" && family != "gnu")) {
            value_refuse(reading, argument);
            return;
        }
        reading.cxx.standard = *value;
        reading.cxx.gnu_extensions = gnu;
        reading.cxx_standard = argument.word;
        return;
    }
    const auto *value = value_find(c_standards, argument.value);
    if (!value) {
        value_refuse(reading, argument);
        return;
    }
    reading.c.standard = *value;
    reading.c.gnu_extensions = gnu;
    reading.c_standard = argument.word;
}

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

/* ---- the preprocessor ---- */

template <MacroActionKind Kind>
static void macro(Reading &reading, const Argument &argument)
{
    reading.macros.push_back({.kind = Kind, .text = argument.value});
}

template <IncludeKind Kind>
static void include_directory(Reading &reading, const Argument &argument)
{
    reading.directories.push_back({.kind = Kind, .path = argument.value});
}

template <bool Only, bool System>
static void dependencies(Reading &reading, const Argument & /*argument*/)
{
    (Only ? reading.dependencies_only : reading.depfile_wanted) = true;
    reading.depfile.depfile_system_headers = System;
}

/* ---- code generation ---- */

static constexpr std::array optimization_levels = {
    ValueName{"", vroom::OptimizationLevel::O1},
    ValueName{"0", vroom::OptimizationLevel::O0},
    ValueName{"1", vroom::OptimizationLevel::O1},
    ValueName{"2", vroom::OptimizationLevel::O2},
    ValueName{"3", vroom::OptimizationLevel::O3},
    ValueName{"g", vroom::OptimizationLevel::O1},
    ValueName{"s", vroom::OptimizationLevel::Size},
    ValueName{"z", vroom::OptimizationLevel::MinimumSize}};

static void optimization_level(Reading &reading, const Argument &argument)
{
    if (argument.value.size() == 1 && argument.value[0] >= '4' &&
        argument.value[0] <= '9') {
        reading.report(Severity::Warning, "warn_drv_optimization_value",
                       {"optimization level '", argument.word,
                        "' is not supported; using '-O3' instead"});
        reading.codegen.level = vroom::OptimizationLevel::O3;
        return;
    }
    choice<&R::codegen, &CodegenRequest::level, optimization_levels>(reading,
                                                                     argument);
}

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

static void cpu(Reading &reading, const Argument &argument)
{
    reading.toolchain.target.cpu = argument.value;
}

static void tuning(Reading &reading, const Argument &argument)
{
    reading.toolchain.target.tuning = argument.value;
}

/* ---- warnings ---- */

/* -W[no-]GROUP, -W[no-]error[=GROUP]; -W alone is -Wextra */
static void warning(Reading &reading, const Argument &argument)
{
    using vroom::WarningState;
    std::string_view group = argument.value;
    const bool off = group.starts_with("no-");
    if (off)
        group.remove_prefix(3);
    if (group.empty())
        group = "extra";
    WarningState state = off ? WarningState::Off : WarningState::On;
    if (group == "error" || group.starts_with("error=")) {
        group.remove_prefix(group == "error" ? 5 : 6);
        state = off ? WarningState::NotError : WarningState::Error;
    }
    reading.warnings.push_back({.group = group, .state = state});
}

template <vroom::WarningState State>
static void pedantic(Reading &reading, const Argument & /*argument*/)
{
    reading.warnings.push_back({.group = "pedantic", .state = State});
}

/* ---- the link ---- */

static void linker_words(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (true) {
        const size_t comma = rest.find(',');
        linker_word_read(reading, text_first(rest, comma));
        if (comma == rest.npos)
            return;
        rest.remove_prefix(comma + 1);
    }
}

static void linker_word(Reading &reading, const Argument &argument)
{
    linker_word_read(reading, argument.value);
}

static void pie(Reading &reading, const Argument &argument)
{
    reading.link_kind = argument.on ? LinkOutput::PositionIndependentExecutable
                                    : LinkOutput::Executable;
}

static void no_standard_libraries(Reading &reading,
                                  const Argument & /*argument*/)
{
    reading.toolchain.startup_files = false;
    reading.toolchain.default_libraries = false;
}

/* ---- the table ---- */

static constexpr OptionTable options(std::to_array<Option<Reading>>({
    /* what the command does */
    Row::flag("-c", stop_after<Action::Object>,
              "Compile and assemble, do not link"),
    Row::flag("-S", stop_after<Action::Assembly>, "Compile to assembly"),
    Row::flag("-E", stop_after<Action::Preprocess>, "Preprocess only"),
    Row::flag("-fsyntax-only", stop_after<Action::Check>,
              "Check the source, write nothing"),
    Row::joined_or_separate("-o", text<&R::output>, "FILE", "Write to FILE"),
    Row::joined_or_separate("-x", language, "LANGUAGE",
                            "The language of the inputs behind it"),
    Row::flag("-v", show_jobs<true>, "Show the jobs as they run"),
    Row::flag("-###", show_jobs<false>, "Show the jobs, run none"),
    Row::flag("--help", ask<Question::Help>, "Show this"),
    Row::flag("-help", ask<Question::Help>),
    Row::flag("--version", ask<Question::Version>, "Show the version"),
    Row::flag("-print-search-dirs", ask<Question::SearchDirectories>),
    Row::flag("--print-search-dirs", ask<Question::SearchDirectories>),
    Row::flag("-print-resource-dir", ask<Question::ResourceDirectory>),
    Row::flag("--print-resource-dir", ask<Question::ResourceDirectory>),
    Row::flag("-print-target-triple", ask<Question::Target>),
    Row::flag("--print-target-triple", ask<Question::Target>),
    Row::flag("-dumpmachine", ask<Question::Target>),
    Row::flag("-pipe", nullptr), /* there are no processes to connect */

    /* the target */
    Row::joined("--target=", text<&R::triple>, "TRIPLE", "Compile for TRIPLE"),
    Row::separate("-target", text<&R::triple>),
    Row::joined("-march=", cpu, "CPU", "Use what CPU has"),
    Row::joined("-mcpu=", cpu),
    Row::joined("-mtune=", tuning, "CPU", "Schedule for CPU"),
    Row::equals_or_separate("--sysroot",
                            text<&R::toolchain, &ToolchainRequest::sysroot>,
                            "DIR", "Look for the system in DIR"),
    Row::joined_or_separate("-isysroot",
                            text<&R::toolchain, &ToolchainRequest::sysroot>),

    /* the language */
    Row::joined("-std=", standard, "STANDARD", "The language's edition"),
    Row::equals_or_separate("--std", standard),
    Row::toggle("-fexceptions", exceptions, "Exceptions"),
    Row::toggle("-fcxx-exceptions", toggle<&R::cxx, &CxxOptions::exceptions>),
    Row::toggle("-frtti", toggle<&R::cxx, &CxxOptions::rtti>,
                "Run-time type information"),
    Row::toggle("-fchar8_t", toggle<&R::cxx, &CxxOptions::char8_type>),
    Row::toggle("-fms-extensions", microsoft_extensions,
                "Microsoft's extensions"),
    Row::joined("-ftemplate-depth=",
                number<&R::cxx, &CxxOptions::template_depth>),
    Row::joined("-fconstexpr-depth=",
                number<&R::cxx, &CxxOptions::constexpr_depth>),
    Row::joined("-fconstexpr-steps=",
                number<&R::cxx, &CxxOptions::constexpr_steps>),

    /* the preprocessor */
    Row::joined_or_separate("-D", macro<MacroActionKind::Define>,
                            "NAME[=VALUE]", "Define a macro"),
    Row::joined_or_separate("-U", macro<MacroActionKind::Undefine>, "NAME",
                            "Undefine a macro"),
    Row::joined_or_separate("-include", macro<MacroActionKind::Include>, "FILE",
                            "Read FILE first"),
    Row::joined_or_separate("-imacros", macro<MacroActionKind::IncludeMacros>),
    Row::joined_or_separate("-I", include_directory<IncludeKind::User>, "DIR",
                            "Look for headers in DIR"),
    Row::joined_or_separate("-iquote", include_directory<IncludeKind::Quote>),
    Row::joined_or_separate("-isystem", include_directory<IncludeKind::System>,
                            "DIR", "As -I, for headers without warnings"),
    Row::joined_or_separate("-idirafter",
                            include_directory<IncludeKind::SystemLast>),
    Row::joined_or_separate("-F", include_directory<IncludeKind::Framework>),
    Row::flag(
        "-undef",
        set<&R::preprocessor, &PreprocessorOptions::predefined_macros, false>),
    Row::flag("-C",
              set<&R::preprocessor, &PreprocessorOptions::keep_comments, true>),
    Row::flag("-P",
              set<&R::preprocessor, &PreprocessorOptions::line_markers, false>),
    Row::flag("-nostdinc",
              set<&R::toolchain, &ToolchainRequest::standard_includes, false>),
    Row::flag(
        "-nostdinc++",
        set<&R::toolchain, &ToolchainRequest::cxx_standard_includes, false>),
    Row::flag("-M", dependencies<true, true>, "Only list the files read"),
    Row::flag("-MM", dependencies<true, false>),
    Row::flag("-MD", dependencies<false, true>,
              "Also write a list of the files read"),
    Row::flag("-MMD", dependencies<false, false>,
              "... without the system's headers"),
    Row::joined_or_separate("-MF", text<&R::depfile, &OutputOptions::depfile>,
                            "FILE", "... to FILE"),
    Row::joined_or_separate("-MT", append<&R::depfile_targets>),
    Row::flag("-MP",
              set<&R::depfile, &OutputOptions::depfile_phony_targets, true>),

    /* code generation */
    Row::joined_or_empty("-O", optimization_level, "LEVEL",
                         "Optimize: 0, 1, 2, 3, g, s or z"),
    Row::flag("-g",
              set<&R::codegen, &CodegenRequest::debug, vroom::DebugInfo::Full>,
              "Debug information"),
    Row::flag("-g0",
              set<&R::codegen, &CodegenRequest::debug, vroom::DebugInfo::None>),
    Row::flag(
        "-g1",
        set<&R::codegen, &CodegenRequest::debug, vroom::DebugInfo::LineTables>),
    Row::flag(
        "-gline-tables-only",
        set<&R::codegen, &CodegenRequest::debug, vroom::DebugInfo::LineTables>),
    Row::toggle("-fpic", relocation<vroom::Relocation::PositionIndependent>,
                "Code for a shared library"),
    Row::toggle("-fPIC", relocation<vroom::Relocation::PositionIndependent>),
    Row::toggle("-fpie",
                relocation<vroom::Relocation::PositionIndependentExecutable>),
    Row::toggle("-fPIE",
                relocation<vroom::Relocation::PositionIndependentExecutable>),
    Row::toggle("-fwrapv", signed_overflow, "Signed overflow wraps"),
    one_of<&R::codegen, &CodegenRequest::visibility, visibilities>(
        "-fvisibility=", "KIND", "Which symbols a shared library shows"),
    Row::toggle("-fomit-frame-pointer",
                toggle_opposite<&R::codegen, &CodegenRequest::frame_pointer>),
    Row::toggle("-fasynchronous-unwind-tables",
                toggle<&R::codegen, &CodegenRequest::unwind_tables>),
    Row::toggle("-funwind-tables",
                toggle<&R::codegen, &CodegenRequest::unwind_tables>),
    /* (clang has no -fno-freestanding) */
    Row::flag("-ffreestanding",
              set<&R::codegen, &CodegenRequest::freestanding, true>,
              "There may be no C library"),
    Row::flag("-fhosted",
              set<&R::codegen, &CodegenRequest::freestanding, false>),
    Row::toggle("-ffunction-sections",
                toggle<&R::codegen, &CodegenRequest::function_sections>),
    Row::toggle("-fdata-sections",
                toggle<&R::codegen, &CodegenRequest::data_sections>),

    /* warnings */
    Row::joined_or_empty("-W", warning, "[no-]GROUP",
                         "Turn a group of warnings on or off"),
    Row::flag(
        "-w",
        set<&R::diagnostics, &vroom::DiagnosticOptions::warnings_off, true>,
        "No warnings"),
    Row::flag("-pedantic", pedantic<vroom::WarningState::On>),
    Row::flag("-pedantic-errors", pedantic<vroom::WarningState::Error>),
    Row::joined("-ferror-limit=",
                number<&R::diagnostics, &vroom::DiagnosticOptions::error_limit>,
                "N", "Stop after N errors; 0: never"),

    /* the link */
    Row::joined_or_separate("-l", link_input<LinkInputKind::Library>, "NAME",
                            "Link the library NAME"),
    Row::joined_or_separate("-L", append<&R::library_directories>, "DIR",
                            "Look for libraries in DIR"),
    Row::joined("-Wl,", linker_words, "WORD,...", "Words for the linker"),
    Row::separate("-Xlinker", linker_word),
    Row::flag("-shared", set<&R::link_kind, LinkOutput::SharedLibrary>,
              "Make a shared library"),
    Row::flag("-static", set<&R::link_kind, LinkOutput::StaticExecutable>,
              "Use no shared library"),
    Row::flag("-r", set<&R::link_kind, LinkOutput::Relocatable>),
    Row::toggle("-pie", pie),
    Row::flag("-rdynamic",
              set<&R::elf, &vroom::ElfLinkOptions::export_dynamic, true>),
    Row::flag("-s", set<&R::link, &vroom::LinkOptions::strip, true>),
    Row::joined_or_separate(
        "-T", text<&R::elf, &vroom::ElfLinkOptions::linker_script>),
    Row::joined_or_separate("-e", text<&R::link, &vroom::LinkOptions::entry>),
    Row::flag("-pthread", set<&R::toolchain, &ToolchainRequest::threads, true>,
              "The program has threads"),
    Row::flag("-nostdlib", no_standard_libraries),
    Row::flag("-nostartfiles",
              set<&R::toolchain, &ToolchainRequest::startup_files, false>),
    Row::flag("-nodefaultlibs",
              set<&R::toolchain, &ToolchainRequest::default_libraries, false>),
    Row::flag(
        "-static-libgcc",
        set<&R::toolchain, &ToolchainRequest::static_compiler_runtime, true>),
    one_of<&R::toolchain, &ToolchainRequest::cxx_library, cxx_libraries>(
        "-stdlib=", "LIBRARY", "The C++ library"),
}));

} // namespace command::clang
#endif
