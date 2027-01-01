/*
 * clang-options.h: every option of the clang and gcc command line.
 *
 * To add one: add its row to `options`.  A row that only stores something uses
 * toggle, set, text or append (clang-reading.h) or number; one whose value is
 * an enumeration's gets a table of ValueName and one_of; one that has to look
 * further gets a function above the table.  What clang refuses is refused in
 * clang's words.  The linker's options are GNU ld's front end's
 * (gnu-linker-options.h); what clang shares with it is passed on.
 * Boundary: included by clang.cpp alone, which reads the words by it and can
 * so ask for an option by options.id("MT") while it is compiled.
 */
#ifndef VCC_COMMAND_CLANG_OPTIONS_H
#define VCC_COMMAND_CLANG_OPTIONS_H

#include "clang-features.h"
#include "clang-reading.h"
#include "command/make-quote.h"
#include "text.h"

namespace command::clang
{

using vroom::Action;
using vroom::CFamilyOptions;
using vroom::CodegenSettings;
using vroom::COptions;
using vroom::CxxOptions;
using vroom::DebugOptions;
using vroom::HeaderUse;
using vroom::IncludeKind;
using vroom::MacroActionKind;
using vroom::OutputOptions;
using vroom::PrecompiledHeader;
using vroom::PreprocessorOptions;
using vroom::RuntimeUse;
using vroom::Severity;
using vroom::ToolchainRequest;

/* ---- values ---- */

using CxxLibraryChoice = std::optional<vroom::CxxLibrary>;
static constexpr std::array cxx_libraries = {
    ValueName{"libc++", CxxLibraryChoice(vroom::CxxLibrary::Libcxx)},
    ValueName{"libstdc++", CxxLibraryChoice(vroom::CxxLibrary::Libstdcxx)},
    ValueName{"vroom", CxxLibraryChoice(vroom::CxxLibrary::Vroom)},
    ValueName{"platform", CxxLibraryChoice()}};

/* ---- what the command does ---- */

template <Question Asked>
static void ask(Reading &reading, const Argument & /*argument*/)
{
    reading.question = Asked;
}

template <Question Asked>
static void ask_about(Reading &reading, const Argument &argument)
{
    reading.question = Asked;
    reading.subject = argument.value;
}

static void ask_libgcc(Reading &reading, const Argument & /*argument*/)
{
    reading.question = Question::FilePath;
    reading.subject = "libgcc.a";
}

static void precompile(Reading &reading, const Argument & /*argument*/)
{
    reading.only_module_file = true;
    reading.action = std::min(reading.action, vroom::Action::Check);
}

template <bool Run>
static void show_jobs(Reading &reading, const Argument & /*argument*/)
{
    reading.command.print_jobs = true;
    reading.command.run_jobs = reading.command.run_jobs && Run;
}

/* (with nothing to compile it is a question) */
static void verbose(Reading &reading, const Argument &argument)
{
    show_jobs<true>(reading, argument);
    reading.is_verbose = true;
}

static constexpr std::array languages = {
    ValueName{"none", InputLanguage{}},
    ValueName{"c", source_in(Language::C)},
    ValueName{"c-header", header_in(Language::C)},
    ValueName{"cpp-output", preprocessed_in(Language::C)},
    ValueName{"c++", source_in(Language::Cxx)},
    ValueName{"c++-header", header_in(Language::Cxx)},
    ValueName{"c++-module", module_unit},
    ValueName{"c++-module-cpp-output", module_unit_preprocessed},
    ValueName{"c++-user-header", header_in(Language::Cxx)},
    ValueName{"c++-system-header", header_in(Language::Cxx)},
    ValueName{"c++-cpp-output", preprocessed_in(Language::Cxx)},
    ValueName{"objective-c++", objective_cxx},
    ValueName{"objective-c++-header", objective_cxx_header},
    ValueName{"objective-c++-cpp-output", objective_cxx_preprocessed},
    ValueName{"objc++-cpp-output", objective_cxx_preprocessed},
    ValueName{"rust", source_in(Language::Rust)},
    ValueName{"assembler", preprocessed_in(Language::Assembler)},
    ValueName{"assembler-with-cpp", source_in(Language::Assembler)}};

static void language(Reading &reading, const Argument &argument)
{
    reading.language_word = argument.value;
    if (argument.value.starts_with("objective-c") &&
        !argument.value.starts_with("objective-c++")) {
        objective_c_refuse(reading);
        return;
    }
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
    ValueName{"iso9899:1990", vroom::CStandard::C89},
    ValueName{"iso9899:199409", vroom::CStandard::C94},
    ValueName{"c99", vroom::CStandard::C99},
    ValueName{"c9x", vroom::CStandard::C99},
    ValueName{"iso9899:1999", vroom::CStandard::C99},
    ValueName{"iso9899:199x", vroom::CStandard::C99},
    ValueName{"c11", vroom::CStandard::C11},
    ValueName{"c1x", vroom::CStandard::C11},
    ValueName{"iso9899:2011", vroom::CStandard::C11},
    ValueName{"iso9899:201x", vroom::CStandard::C11},
    ValueName{"c17", vroom::CStandard::C17},
    ValueName{"iso9899:2017", vroom::CStandard::C17},
    ValueName{"iso9899:2018", vroom::CStandard::C17},
    ValueName{"c18", vroom::CStandard::C17},
    ValueName{"c23", vroom::CStandard::C23},
    ValueName{"c2x", vroom::CStandard::C23},
    ValueName{"iso9899:2024", vroom::CStandard::C23},
    ValueName{"c2y", vroom::CStandard::C2y},
    ValueName{"gnu89", vroom::CStandard::C89},
    ValueName{"gnu90", vroom::CStandard::C89},
    ValueName{"gnu99", vroom::CStandard::C99},
    ValueName{"gnu9x", vroom::CStandard::C99},
    ValueName{"gnu1x", vroom::CStandard::C11},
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
            reading.value_refuse(argument);
            return;
        }
        reading.cxx.standard = *value;
        reading.cxx.gnu_extensions = gnu;
        reading.cxx_standard = argument.word;
        return;
    }
    const auto *value = value_find(c_standards, argument.value);
    if (!value) {
        reading.value_refuse(argument);
        return;
    }
    reading.c.standard = *value;
    reading.c.gnu_extensions = gnu;
    reading.c_standard = argument.word;
}

/* the oldest standard of either language, without extensions */
static void ansi(Reading &reading, const Argument & /*argument*/)
{
    reading.c.standard = vroom::CStandard::C89;
    reading.c.gnu_extensions = false;
    reading.cxx.standard = vroom::CxxStandard::Cxx98;
    reading.cxx.gnu_extensions = false;
}

/* -Wa,WORD,... and -Xassembler WORD: a compiler that is its own assembler has
   little to pass on */
static void assembler_words(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    while (!rest.empty()) {
        const std::string_view word = text_cut(rest, ',');
        if (word == "--noexecstack")
            reading.assembler.executable_stack = false;
        else if (word == "--execstack")
            reading.assembler.executable_stack = true;
        else if (word == "--fatal-warnings")
            reading.assembler.warnings_refused = true;
        else if (word == "--crel" || word == "--allow-experimental-crel")
            continue; /* smaller relocations; every linker takes the others */
        else if (word == "-fdebug-compilation-dir" && !rest.empty())
            reading.debug().directory = text_cut(rest, ',');
        else
            reading.report(
                Severity::Error, "err_drv_unsupported_option_argument",
                {"unsupported argument '", word, "' to option '-Wa,'"});
    }
}

/* ---- the preprocessor ---- */

static void unsupported(Reading &reading, const Argument &argument)
{
    reading.report(Severity::Error, "err_drv_clang_unsupported",
                   {"the compiler does not support '", argument.word, "'"});
}

/* -MQ: a target as -MT's, written so that make reads it as one name */
static void quoted_target(Reading &reading, const Argument &argument)
{
    reading.depfile_targets.push_back(
        make_quote(reading.invocation.storage, argument.value));
}

template <MacroActionKind Kind>
static void macro(Reading &reading, const Argument &argument)
{
    reading.macros.push_back({.kind = Kind, .text = argument.value});
}

static void first_header(Reading &reading, const Argument &argument)
{
    macro<MacroActionKind::Include>(reading, argument);
    for (const std::string_view word : reading.front_end_words)
        if (word.data() == argument.word.data())
            return;
    reading.command.first_headers.push_back(argument.value);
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

static void commands_path(Reading &reading, const Argument &argument)
{
    reading.command.commands_path =
        reading.command.storage.text_copy(argument.value);
}

template <IncludeKind Kind>
static void prefixed_directory(Reading &reading, const Argument &argument)
{
    reading.prefixed_directories.push_back(
        {.kind = Kind,
         .path = reading.invocation.storage.text_join(
             {reading.include_prefix, argument.value})});
}

/* options between the two may be without effect: no word of it */
static void unused_quiet_begin(Reading &reading, const Argument & /*argument*/)
{
    if (!reading.quiet_part)
        reading.quiet_part = {.unimplemented = reading.unimplemented,
                              .optimizations =
                                  reading.ignored_optimizations.size(),
                              .words = reading.unused_words.size()};
}
static void unused_quiet_end(Reading &reading, const Argument & /*argument*/)
{
    if (!reading.quiet_part)
        return;
    reading.unimplemented = reading.quiet_part->unimplemented;
    reading.ignored_optimizations.resize(reading.quiet_part->optimizations);
    reading.unused_words.resize(reading.quiet_part->words);
    reading.quiet_part.reset();
}

/* ---- code generation ---- */

static constexpr std::array<std::string_view, 3> debug_compressions = {
    "zlib", "zstd", "none"};
static void compressed_debug(Reading &reading, const Argument &argument)
{
    not_implemented_one_of<Unimplemented::CompressedDebug, debug_compressions>(
        reading, {.word = argument.word,
                  .value = argument.value,
                  .on = argument.value != "none"});
}

static constexpr std::array optimization_levels = {
    ValueName{"", vroom::OptimizationLevel::O1},
    ValueName{"0", vroom::OptimizationLevel::O0},
    ValueName{"1", vroom::OptimizationLevel::O1},
    ValueName{"2", vroom::OptimizationLevel::O2},
    ValueName{"3", vroom::OptimizationLevel::O3},
    ValueName{"fast", vroom::OptimizationLevel::O3},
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
        reading.settings().level = vroom::OptimizationLevel::O3;
        return;
    }
    if (argument.value == "fast")
        fast_math(reading, argument);
    choice<&R::settings, &CodegenSettings::level, optimization_levels>(
        reading, argument);
}

static void split_dwarf_off(Reading &reading, const Argument & /*argument*/)
{
    not_implemented<Unimplemented::SplitDwarf>(reading, {.on = false});
}

static void gcc_parameter(Reading &reading, const Argument &argument)
{
    const bool is_one_word = argument.word.contains('=');
    reading.unused_words.push_back(
        is_one_word ? argument.word
                    : reading.invocation.storage.text_join(
                          {argument.word, " ", argument.value}));
}

/* -gdwarf-N: debug information too, when there is none yet */
static void dwarf_version(Reading &reading, const Argument &argument)
{
    uint8_t version = 0;
    if (!number_parse(argument.value, version) || version < 2 || version > 5) {
        reading.unknown_refuse(argument.word);
        return;
    }
    reading.debug().dwarf_version = version;
    if (reading.debug().level == vroom::DebugInfo::None)
        reading.debug().level = vroom::DebugInfo::Full;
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
    reading.warning_words.push_back(argument.word);
    WarningState state = off ? WarningState::Off : WarningState::On;
    if (group == "error" || group.starts_with("error=")) {
        group.remove_prefix(group == "error" ? 5 : 6);
        state = off ? WarningState::NotError : WarningState::Error;
    }
    reading.warnings.push_back({.group = group, .state = state});
}

/* a frame of more bytes than that is warned of */
static void frame_limit(Reading &reading, const Argument &argument)
{
    uint64_t limit = 0;
    if (!number_parse(argument.value, limit)) {
        reading.value_refuse(argument);
        return;
    }
    reading.settings().frame_size_limit = limit;
    reading.warning_words.push_back(argument.word);
}

static bool is_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static bool is_expected_prefix(std::string_view prefix)
{
    if (prefix.empty() || !is_letter(prefix.front()))
        return false;
    for (const char c : prefix)
        if (!is_letter(c) && (c < '0' || c > '9') && c != '-' && c != '_')
            return false;
    return true;
}
static void expected_prefixes(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    if (rest.empty() && !argument.word.ends_with('='))
        rest = "expected";
    do {
        const std::string_view prefix = text_cut(rest, ',');
        if (!is_expected_prefix(prefix)) {
            reading.report(
                Severity::Error, "err_drv_invalid_value",
                {"invalid value '", prefix,
                 "' in '-verify=': a prefix begins with a letter and has "
                 "letters, digits, '-' and '_'"});
            return;
        }
        bool is_known = false;
        for (const std::string_view one : reading.expected_prefixes)
            is_known = is_known || one == prefix;
        if (!is_known)
            reading.expected_prefixes.push_back(prefix);
    } while (!rest.empty());
}

static void unexpected_ignored(Reading &reading, const Argument &argument)
{
    vroom::ExpectedDiagnostics &expected = reading.diagnostics().expected;
    std::string_view rest = argument.value;
    if (rest.empty())
        rest = "error,warning,remark,note";
    while (!rest.empty()) {
        const std::string_view level = text_cut(rest, ',');
        if (level == "error")
            expected.errors_ignored = true;
        else if (level == "warning")
            expected.warnings_ignored = true;
        else if (level == "remark")
            expected.remarks_ignored = true;
        else if (level == "note")
            expected.notes_ignored = true;
        else
            reading.value_refuse(argument);
    }
}

template <vroom::WarningState State>
static void pedantic(Reading &reading, const Argument & /*argument*/)
{
    reading.warnings.push_back({.group = "pedantic", .state = State});
    if (State == vroom::WarningState::Error)
        reading.invocation.diagnostics.pedantic_errors = true;
}

/* ---- the link ---- */

/* -Wl,WORD,...: to the linker, one by one */
static void linker_words(Reading &reading, const Argument &argument)
{
    std::string_view rest = argument.value;
    do {
        gnu_linker::word_read(reading.linker, text_cut(rest, ','));
    } while (!rest.empty());
}

/* -Xlinker WORD */
static void linker_word(Reading &reading, const Argument &argument)
{
    gnu_linker::word_read(reading.linker, argument.value);
}

/* -nopie, a name of clang's own */
static void no_pie(Reading &reading, const Argument & /*argument*/)
{
    gnu_linker::word_read(reading.linker, "-no-pie");
}

/* where the command's relative paths start from */
static void working_directory(Reading &reading, const Argument &argument)
{
    vroom::Invocation &invocation = reading.invocation;
    invocation.directory =
        argument.value.starts_with('/')
            ? argument.value
            : invocation.storage.text_join(
                  {invocation.directory, "/", argument.value});
}

static void dynamic_library(Reading &reading, const Argument & /*argument*/)
{
    gnu_linker::word_read(reading.linker, "-shared");
}

/* -F: for headers and for the link */
static void framework_directory(Reading &reading, const Argument &argument)
{
    include_directory<IncludeKind::Framework>(reading, argument);
    reading.linker.framework_directories.push_back(argument.value);
}

static void export_dynamic(Reading &reading, const Argument & /*argument*/)
{
    gnu_linker::word_read(reading.linker, "-export-dynamic");
}

static void no_standard_libraries(Reading &reading,
                                  const Argument & /*argument*/)
{
    reading.runtime().startup_files = false;
    reading.runtime().default_libraries = false;
}

static void no_standard_headers(Reading &reading, const Argument & /*argument*/)
{
    reading.headers() = {
        .compiler = false, .c_library = false, .cxx_library = false};
}

static void no_system_headers(Reading &reading, const Argument & /*argument*/)
{
    reading.headers().c_library = false;
    reading.headers().cxx_library = false;
}

/* ---- the table ---- */

static constexpr OptionTable options(
    "-",
    std::to_array<Option<Reading>>({
        /* what the command does */
        Row::flag("c", stop_after<Action::Object>,
                  "Compile and assemble, do not link"),
        Row::flag("S", stop_after<Action::Assembly>, "Compile to assembly"),
        Row::flag("precompile", precompile,
                  "Write only the file that a module's importers read")
            .two_dashes(),
        Row::flag("E", stop_after<Action::Preprocess>, "Preprocess only"),
        Row::flag("preprocess", stop_after<Action::Preprocess>).two_dashes(),
        Row::joined_or_separate("o", text<&R::output>, "FILE", "Write to FILE"),
        Row::joined_or_separate("x", language, "LANGUAGE",
                                "The language of the inputs behind it"),
        Row::flag("v", verbose, "Show the jobs as they run"),
        Row::flag("###", show_jobs<false>, "Show the jobs, run none"),
        Row::flag("help", ask<Question::Help>, "Show this").either_dash(),
        Row::flag("version", ask<Question::Version>, "Show the version")
            .two_dashes(),
        Row::flag("print-search-dirs", ask<Question::SearchDirectories>)
            .either_dash(),
        Row::equals("print-prog-name", ask_about<Question::ProgramPath>, "NAME",
                    "Show the path of a tool")
            .either_dash(),
        Row::equals("print-file-name", ask_about<Question::FilePath>, "FILE",
                    "Show the path of a library")
            .either_dash(),
        Row::flag("print-libgcc-file-name", ask_libgcc).either_dash(),
        Row::flag("print-resource-dir", ask<Question::ResourceDirectory>)
            .either_dash(),
        Row::flag("print-runtime-dir", ask<Question::RuntimeDirectory>)
            .either_dash(),
        Row::flag("print-targets", ask<Question::Targets>,
                  "Show the processors there is code for")
            .either_dash(),
        Row::flag("help-hidden", ask<Question::DeveloperHelp>,
                  "Show this and the options for vroom's developers")
            .two_dashes(),
        Row::equals_or_separate("explain", ask_about<Question::Explanation>,
                                "ID", "Explain the diagnostic ID")
            .two_dashes(),
        Row::flag("fix",
                  set<&R::presentation, &Presentation::fixes_applied, true>,
                  "Apply the fixes that messages suggest")
            .two_dashes(),
        Row::flag("print-target-triple", ask<Question::Target>).either_dash(),
        Row::flag("print-effective-triple", ask<Question::Target>)
            .either_dash(),
        Row::flag("dumpmachine", ask<Question::Target>),
        Row::flag("dumpversion", ask<Question::VersionNumber>),
        /* (no comment names the compiler; paths are as they were given) */
        Row::flag("Qn", nullptr),
        Row::flag("Qy", nullptr),
        Row::flag("canonical-prefixes", nullptr),
        Row::flag("no-canonical-prefixes", nullptr),
        Row::flag("pipe", nullptr)
            .either_dash(), /* there are no processes to connect */

        /* the target */
        Row::equals("target", text<&R::triple>, "TRIPLE", "Compile for TRIPLE")
            .two_dashes(),
        Row::separate("target", text<&R::triple>),
        Row::equals_or_separate("sysroot",
                                text<&R::toolchain, &ToolchainRequest::sysroot>,
                                "DIR", "Look for the system in DIR")
            .two_dashes(),
        Row::joined_or_separate(
            "isysroot", text<&R::toolchain, &ToolchainRequest::sysroot>),

        Row::equals_or_separate(
            "resource-dir",
            text<&R::toolchain, &ToolchainRequest::resource_directory>, "DIR",
            "Where vroom's own headers are"),
        Row::equals("gcc-install-dir",
                    text<&R::toolchain, &ToolchainRequest::gcc_directory>,
                    "DIR", "Use the GCC in DIR: .../lib/gcc/TRIPLE/VERSION")
            .two_dashes(),
        Row::equals("gcc-toolchain",
                    text<&R::toolchain, &ToolchainRequest::gcc_root>, "DIR",
                    "Use the newest GCC in DIR/lib/gcc")
            .two_dashes(),

        Row::joined_or_separate("B", append<&R::prefixes>, "DIR",
                                "Look for startup files in DIR first"),
        Row::separate("arch", text<&R::architecture_word>, "PROCESSOR",
                      "macOS: arm64 or x86_64"),
        Row::equals_or_separate("working-directory", working_directory, "DIR",
                                "Where relative paths start from"),

        /* the language */
        Row::equals("std", standard, "STANDARD", "The language's edition"),
        Row::equals_or_separate("std", standard).two_dashes(),

        Row::flag("ansi", ansi),
        Row::flag("trigraphs",
                  set<&R::family, &CFamilyOptions::trigraphs, true>),
        Row::joined("Wa,", assembler_words, "WORD,...",
                    "Words for the assembler"),
        Row::separate("Xassembler", assembler_words),
        /* (words_expand has taken them with their words) */
        Row::separate("Xclang", nullptr),
        Row::separate("Xpreprocessor", nullptr),
        Row::separate("target-feature", target_feature),

        /* the preprocessor */
        Row::joined_or_separate("D", macro<MacroActionKind::Define>,
                                "NAME[=VALUE]", "Define a macro"),
        Row::joined_or_separate("U", macro<MacroActionKind::Undefine>, "NAME",
                                "Undefine a macro"),
        Row::joined_or_separate("include", first_header, "FILE",
                                "Read FILE first")
            .either_dash(),
        Row::joined_or_separate("imacros",
                                macro<MacroActionKind::IncludeMacros>)
            .either_dash(),
        Row::joined_or_separate("I", include_directory<IncludeKind::User>,
                                "DIR", "Look for headers in DIR"),
        Row::joined_or_separate("iquote",
                                include_directory<IncludeKind::Quote>),
        Row::joined_or_separate("isystem",
                                include_directory<IncludeKind::System>, "DIR",
                                "As -I, for headers without warnings"),
        Row::joined_or_separate("idirafter",
                                include_directory<IncludeKind::SystemLast>),
        Row::joined_or_separate("cxx-isystem",
                                include_directory<IncludeKind::SystemCxx>,
                                "DIR", "... for C++ alone"),
        Row::joined_or_separate("iprefix", text<&R::include_prefix>),
        Row::joined_or_separate("iwithprefix",
                                prefixed_directory<IncludeKind::SystemLast>),
        Row::joined_or_separate("iwithprefixbefore",
                                prefixed_directory<IncludeKind::User>),
        Row::joined_or_separate("iwithsysroot", append<&R::sysroot_directories>,
                                "DIR",
                                "As -isystem, for DIR below the sysroot"),
        Row::joined_or_separate("stdlib++-isystem",
                                append<&R::cxx_library_directories>, "DIR",
                                "The C++ library's headers are in DIR"),
        Row::joined_or_separate("F", framework_directory, "DIR",
                                "macOS: look for frameworks in DIR"),
        Row::joined_or_separate(
            "iframework", include_directory<IncludeKind::SystemFramework>),
        Row::separate("ivfsoverlay",
                      not_implemented<Unimplemented::FileOverlay>),
        Row::flag("undef", set<&R::preprocessor,
                               &PreprocessorOptions::predefined_macros, false>),
        Row::flag(
            "C",
            set<&R::preprocessor, &PreprocessorOptions::keep_comments, true>),
        Row::flag(
            "P",
            set<&R::preprocessor, &PreprocessorOptions::line_markers, false>),
        Row::flag("nostdinc", no_standard_headers),
        Row::flag("nostdlibinc", no_system_headers),
        Row::flag("nobuiltininc",
                  set<&R::headers, &HeaderUse::compiler, false>),
        Row::flag("nostdinc++",
                  set<&R::headers, &HeaderUse::cxx_library, false>),
        Row::equals("embed-dir", append<&R::embed_directories>, "DIR",
                    "Look for #embed's files in DIR")
            .two_dashes(),
        Row::flag("dM",
                  set<&R::preprocessor, &PreprocessorOptions::macro_listing,
                      vroom::MacroListing::Only>,
                  "With -E: only the macros"),
        Row::flag("dD",
                  set<&R::preprocessor, &PreprocessorOptions::macro_listing,
                      vroom::MacroListing::Beside>,
                  "With -E: the macros too"),
        Row::flag(
            "H",
            set<&R::preprocessor, &PreprocessorOptions::includes_listed, true>,
            "Show each header that is read"),
        Row::flag(
            "trace-includes",
            set<&R::preprocessor, &PreprocessorOptions::includes_listed, true>)
            .two_dashes(),
        Row::flag("CC", unsupported),
        Row::flag("traditional", unsupported),
        Row::flag("traditional-cpp", unsupported),
        Row::flag("emit-pch", set<&R::precompiles, true>,
                  "Make a precompiled header"),
        Row::separate("include-pch",
                      text<&R::precompiled, &PrecompiledHeader::path>, "FILE",
                      "Start with a precompiled header"),
        Row::flag("ignore-pch",
                  set<&R::precompiled, &PrecompiledHeader::replaced, true>,
                  "Read the headers of -include-pch instead"),
        Row::flag("building-pch-with-obj", nullptr),
        Row::flag("M", dependencies<true, true>, "Only list the files read"),
        Row::flag("MM", dependencies<true, false>),
        Row::flag("MD", dependencies<false, true>,
                  "Also write a list of the files read"),
        Row::flag("MMD", dependencies<false, false>,
                  "... without the system's headers"),
        Row::joined_or_separate("MF",
                                text<&R::depfile, &OutputOptions::depfile>,
                                "FILE", "... to FILE"),
        Row::joined_or_separate("MT", append<&R::depfile_targets>, "TARGET",
                                "What the list is of"),
        Row::joined_or_separate("MQ", quoted_target, "TARGET",
                                "... with make's characters quoted"),
        Row::flag(
            "MP",
            set<&R::depfile, &OutputOptions::depfile_phony_targets, true>),

        Row::flag("MG", set<&R::missing_headers, true>,
                  "With -M: list headers that are not there too"),

        Row::joined_or_separate("MJ", commands_path, "FILE",
                                "Add the command to FILE, as a part of a "
                                "compile_commands.json"),

        /* code generation */
        Row::joined_or_empty("O", optimization_level, "LEVEL",
                             "Optimize: 0, 1, 2, 3, g, s or z"),
        Row::flag("g",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>,
                  "Debug information"),
        Row::flag("g0",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::None>),
        Row::flag(
            "g1",
            set<&R::debug, &DebugOptions::level, vroom::DebugInfo::LineTables>),
        Row::flag(
            "gline-tables-only",
            set<&R::debug, &DebugOptions::level, vroom::DebugInfo::LineTables>),
        /* (which debugger it is for makes no difference) */
        Row::flag("g2",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("g3",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("gfull",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("glldb",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("ggdb",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag(
            "ggdb1",
            set<&R::debug, &DebugOptions::level, vroom::DebugInfo::LineTables>),
        Row::flag("ggdb2",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("ggdb3",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("gdwarf",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::Full>),
        Row::flag("ggdb0",
                  set<&R::debug, &DebugOptions::level, vroom::DebugInfo::None>),
        Row::joined("gdwarf-", dwarf_version, "VERSION",
                    "... of DWARF 2, 3, 4 or 5"),
        /* (names are whole, which every debugger reads) */
        Row::flag("gsimple-template-names", nullptr),
        Row::flag("gno-simple-template-names", nullptr),
        Row::equals_or_alone("gsplit-dwarf",
                             not_implemented<Unimplemented::SplitDwarf>),
        Row::flag("gno-split-dwarf", split_dwarf_off),
        Row::equals_or_alone("gz", compressed_debug),
        Row::separate("dwarf-debug-producer",
                      text<&R::debug, &DebugOptions::producer>),

        /* asked for and not there */
        Row::flag("coverage", not_implemented<Unimplemented::Coverage>)
            .either_dash(),
        Row::flag("pg", not_implemented<Unimplemented::CallCounts>),
        Row::equals_or_alone("save-temps",
                             not_implemented<Unimplemented::SavedTemporaries>)
            .either_dash(),
        /* (gcc's knobs; clang takes the option and has none of them) */
        Row::equals_or_separate("param", gcc_parameter).two_dashes(),
        Row::equals("specs", gcc_parameter).either_dash(),
        Row::separate("serialize-diagnostics",
                      not_implemented<Unimplemented::SerializedDiagnostics>)
            .two_dashes(),
        Row::equals("Rpass",
                    not_implemented<Unimplemented::OptimizationRemarks>),
        Row::equals("Rpass-missed",
                    not_implemented<Unimplemented::OptimizationRemarks>),
        Row::equals("Rpass-analysis",
                    not_implemented<Unimplemented::OptimizationRemarks>),
        Row::flag("emit-llvm", not_implemented<Unimplemented::LlvmOutput>),

        /* warnings */
        Row::joined_or_empty("W", warning, "[no-]GROUP",
                             "Turn a group of warnings on or off"),
        Row::equals("Wframe-larger-than", frame_limit, "BYTES",
                    "Warn of a function that takes more of the stack"),
        Row::flag(
            "w",
            set<&R::diagnostics, &vroom::DiagnosticOptions::warnings_off, true>,
            "No warnings"),
        Row::flag("Qunused-arguments", set<&R::unused_quiet, true>,
                  "Do not warn of options without effect"),
        Row::flag("start-no-unused-arguments", unused_quiet_begin,
                  "... of those between this")
            .two_dashes(),
        Row::flag("end-no-unused-arguments", unused_quiet_end, "... and this")
            .two_dashes(),
        Row::equals_or_alone("verify", expected_prefixes, "PREFIX,...",
                             "Compare the diagnostics with the comments of the "
                             "source that expect them"),
        Row::equals_or_alone("verify-ignore-unexpected", unexpected_ignored,
                             "error,warning,remark,note",
                             "... and let be those that no comment expects"),
        Row::flag("pedantic", pedantic<vroom::WarningState::On>).either_dash(),
        Row::flag("pedantic-errors", pedantic<vroom::WarningState::Error>)
            .either_dash(),

        /* the link */
        Row::joined_or_separate("l", linker_option, "NAME",
                                "Link the library NAME"),
        Row::joined_or_separate("L", linker_option, "DIR",
                                "Look for libraries in DIR"),
        Row::joined("Wl,", linker_words, "WORD,...", "Words for the linker"),
        Row::separate("Xlinker", linker_word),
        Row::flag("shared", linker_option, "Make a shared library")
            .either_dash(),
        Row::flag("static", set<&R::link_static, true>, "Use no shared library")
            .either_dash(),
        Row::flag("static-pie", set<&R::link_static_pie, true>,
                  "A position-independent program without shared libraries"),
        Row::flag("r", linker_option),
        Row::toggle("pie", linker_option),
        /* macOS' */
        Row::flag("dynamiclib", dynamic_library, "macOS: a dynamic library"),
        Row::flag("bundle", linker_option),
        Row::separate("bundle_loader", linker_option),
        Row::separate("install_name", linker_option),
        Row::separate("current_version", linker_option),
        Row::separate("compatibility_version", linker_option),
        Row::separate("exported_symbols_list", linker_option),
        Row::separate("unexported_symbols_list", linker_option),
        Row::separate("undefined", linker_option),
        Row::separate("rpath", linker_option),
        Row::flag("dead_strip", linker_option),
        Row::flag("headerpad_max_install_names", linker_option),
        Row::flag("nopie", no_pie),
        Row::joined_or_separate("u", linker_option),
        Row::joined_or_separate("z", linker_option),
        Row::flag("rdynamic", export_dynamic),
        Row::flag("s", linker_option),
        Row::joined_or_separate("T", linker_option),
        Row::joined_or_separate("e", linker_option),
        Row::flag("pthread", set<&R::runtime, &RuntimeUse::threads, true>,
                  "The program has threads"),
        Row::flag("nostdlib", no_standard_libraries),
        Row::flag("nostartfiles",
                  set<&R::runtime, &RuntimeUse::startup_files, false>),
        Row::flag("nodefaultlibs",
                  set<&R::runtime, &RuntimeUse::default_libraries, false>),
        Row::flag("nostdlib++",
                  set<&R::runtime, &RuntimeUse::cxx_library, false>),
        Row::flag("static-libstdc++",
                  set<&R::runtime, &RuntimeUse::cxx_library_is_static, true>),
        Row::flag(
            "shared-libgcc",
            set<&R::runtime, &RuntimeUse::compiler_runtime_is_static, false>),
        /* (there is one linker and one compiler runtime of each target) */
        Row::equals("rtlib", nullptr).either_dash(),
        Row::equals("unwindlib", nullptr).either_dash(),
        Row::equals("ld-path", nullptr).two_dashes(),
        Row::flag(
            "static-libgcc",
            set<&R::runtime, &RuntimeUse::compiler_runtime_is_static, true>),
        one_of<&R::whole, &vroom::Invocation::cxx_library, cxx_libraries>(
            "stdlib", "LIBRARY", "The C++ library")
            .or_empty(),
    }));

} // namespace command::clang
#endif
