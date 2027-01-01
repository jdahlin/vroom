/*
 * clang-reading.h: the state of reading one clang command line.
 *
 * Purpose: what the options of clang-options.h and clang-features.h
 * write to while the words are read, and clang.cpp makes the invocation of
 * when all are.
 * Boundary: private to the clang front end.  A field is what was said so far;
 * a choice that depends on several words waits for clang.cpp's finish.
 */
#ifndef VCC_COMMAND_CLANG_READING_H
#define VCC_COMMAND_CLANG_READING_H

#include <optional>
#include <string_view>

#include "clang-unimplemented.h"
#include "command-reading.h"
#include "command/clang.h"
#include "gnu-linker-reading.h"
#include "option-effects.h"

namespace command::clang
{

enum class Language : uint8_t { BySuffix, C, Cxx, Rust, Assembler };

/* what a suffix, or -x for the inputs behind it, says of a source */
struct InputLanguage {
    Language language = Language::BySuffix;
    bool is_header = false;
    bool is_preprocessed = false;
    bool is_objective = false; /* Objective-C++ */
    bool is_module_unit = false;
    bool is_module_file = false;
};
consteval InputLanguage source_in(Language language)
{
    return {.language = language};
}
consteval InputLanguage header_in(Language language)
{
    return {.language = language, .is_header = true};
}
consteval InputLanguage preprocessed_in(Language language)
{
    return {.language = language, .is_preprocessed = true};
}

inline constexpr InputLanguage objective_cxx = {.language = Language::Cxx,
                                                .is_objective = true};
inline constexpr InputLanguage objective_cxx_header = {
    .language = Language::Cxx, .is_header = true, .is_objective = true};
inline constexpr InputLanguage objective_cxx_preprocessed = {
    .language = Language::Cxx, .is_preprocessed = true, .is_objective = true};

inline constexpr InputLanguage module_unit = {.language = Language::Cxx,
                                              .is_module_unit = true};
inline constexpr InputLanguage module_unit_preprocessed = {
    .language = Language::Cxx, .is_preprocessed = true, .is_module_unit = true};

/* the first word after the program: this command asks what modules another one,
   behind "--", provides and needs (clang-scan-deps') */
inline constexpr std::string_view module_scan_word = "-format=p1689";

struct Reading : CommandReading {
    /* the command as a whole */
    bool cxx_program = false; /* clang++: C sources are C++ */
    vroom::Action action = vroom::Action::Link;
    std::optional<std::string_view> output; /* -o */
    InputLanguage language;                 /* -x */
    bool precompiles = false;      /* -emit-pch: each source as a header is */
    bool scans_modules = false;    /* module_scan_word */
    bool only_module_file = false; /* --precompile */
    bool is_verbose = false;       /* -v */
    /* -fmodule-output; an empty value: beside the object */
    std::optional<std::string_view> module_output;

    /* Where an option's value goes.  The groups that the invocation has once
       are the invocation's own, so a row writes to the place that is read */
    vroom::PreprocessorOptions &preprocessor()
    {
        return invocation.preprocessor;
    }
    vroom::PrecompiledHeader &precompiled()
    {
        return invocation.preprocessor.precompiled;
    }
    vroom::CodegenRequest &codegen()
    {
        return invocation.codegen;
    }
    vroom::CodegenSettings &settings()
    {
        return invocation.codegen.settings;
    }
    vroom::FloatOptions &floating()
    {
        return invocation.codegen.settings.floating;
    }
    vroom::DebugOptions &debug()
    {
        return invocation.codegen.settings.debug;
    }
    vroom::StackGuard &stack_guard()
    {
        return invocation.codegen.settings.stack_guard;
    }
    vroom::BranchProtection &branches()
    {
        return invocation.codegen.settings.branches;
    }
    vroom::DiagnosticOptions &diagnostics()
    {
        return invocation.diagnostics;
    }
    vroom::InspectionOptions &inspection()
    {
        return invocation.inspection;
    }
    vroom::TokenInspection &tokens()
    {
        return invocation.inspection.tokens;
    }
    vroom::CxxInspection &cxx_inspection()
    {
        return invocation.inspection.cxx;
    }
    vroom::VirInspection &vir()
    {
        return invocation.inspection.vir;
    }
    vroom::ToolchainRequest &toolchain()
    {
        return invocation.toolchain;
    }
    vroom::Invocation &whole()
    {
        return invocation;
    }
    vroom::HeaderUse &headers()
    {
        return invocation.headers;
    }
    vroom::RuntimeUse &runtime()
    {
        return invocation.runtime;
    }
    Presentation &presentation()
    {
        return command.presentation;
    }

    /* each source has its language's, so they wait for the last word */
    vroom::CFamilyOptions family; /* for `c` and `cxx`, whose own is unused */
    vroom::COptions c;
    vroom::CxxOptions cxx;
    vroom::RustOptions rust;
    vroom::AssemblerOptions assembler;
    std::string_view c_standard, cxx_standard; /* the -std words; or empty */

    /* lists that grow; finish() makes arrays of them */
    List<std::string_view> rust_words; /* the options that only Rust has */
    List<std::string_view> rust_conditions, rust_attributes;
    List<vroom::RustExternal> rust_externals;
    List<vroom::RustLint> rust_lints;
    List<vroom::RustRemap> rust_remaps;
    List<vroom::MacroAction> macros;
    List<vroom::IncludeDirectory> directories;
    /* -iwithprefix, -iwithprefixbefore: DIR behind the -iprefix so far */
    std::string_view include_prefix;
    List<vroom::IncludeDirectory> prefixed_directories;
    List<std::string_view> sysroot_directories;     /* -iwithsysroot */
    List<std::string_view> front_end_words;         /* -Xclang's */
    List<std::string_view> cxx_library_directories; /* -stdlib++-isystem */
    List<std::string_view> embed_directories;
    List<std::string_view> prefixes; /* -B */
    List<vroom::ModuleSource> modules;
    List<common::PathPrefix> shown_prefixes, debug_prefixes;
    List<std::string_view> builtins_disabled;
    List<vroom::WarningChoice> warnings;
    List<std::string_view> expected_prefixes; /* -verify */
    /* -x, and no input behind it yet */
    std::string_view language_word;
    bool input_unnamed = false; /* "-", and no -x says of what language */
    List<std::string_view> cpu_features;
    List<std::string_view> target_features; /* -target-feature */

    /* words that a message may have to name */
    std::string_view triple;              /* --target; empty: the default */
    std::string_view architecture_word;   /* -arch */
    std::string_view system_version_word; /* -mmacos-version-min=... */
    /* -march=, -mcpu= and -mtune=, where the command has them */
    std::optional<std::string_view> architecture_name, processor_name,
        tuning_name;
    List<std::string_view> feature_words; /* cpu_features' options */
    UnimplementedOptions unimplemented;
    List<std::string_view> ignored_optimizations;
    List<std::string_view> unused_words;
    bool unused_quiet = false; /* -Qunused-arguments */
    /* --start-no-unused-arguments: what there was when it came */
    struct QuietPart {
        UnimplementedOptions unimplemented;
        uint32_t optimizations = 0, words = 0;
    };
    std::optional<QuietPart> quiet_part;
    List<std::string_view> warning_words; /* the -W words of names */

    /* -M and its family */
    bool dependencies_only = false; /* -M, -MM */
    bool depfile_wanted = false;    /* -MD, -MMD */
    bool missing_headers = false;   /* -MG */
    vroom::OutputOptions depfile;   /* all but `main` */
    List<std::string_view> depfile_targets;

    /* The link: the linker's own words, read by its front end.  What clang
       and the linker both have (-L, -s, -shared) is passed on as well, so it
       means what the linker says and is written once */
    gnu_linker::Reading linker;
    bool link_static = false; /* -static: more than the linker's word */
    bool link_static_pie = false;

    explicit Reading(ParsedCommand &to) : CommandReading(to), linker(to)
    {
        /* what clang asks of a linker, unless the command says otherwise */
        linker.elf.eh_frame_header = true;
        linker.elf.hash = vroom::SymbolHash::Gnu;
    }
};

using R = Reading;
using Row = OptionRow<Reading>;

/* of several, the one that stops first holds (clang) */
template <vroom::Action Stop>
void stop_after(Reading &reading, const Argument & /*argument*/)
{
    reading.action = std::min(reading.action, Stop);
}

/* ---- the parts of the front end ---- */

/* clang-sources.cpp: a word that is no option; and after the last one, each
   source's language and the names of its files */
void input_read(Reading &reading, std::string_view word);
void sources_finish(Reading &reading);
bool has_c_source(const Reading &reading);
void objective_c_refuse(Reading &reading);
/* the program is called clang++ */
bool is_cxx_program(std::string_view path);

/* clang-warnings.cpp: after the last word, what the command asked for in vain */
void warn(Reading &reading, std::string_view group, std::string_view id,
          std::initializer_list<std::string_view> parts);
void ignored_options_warn(Reading &reading);
void unimplemented_warn(Reading &reading);
void unknown_warnings_warn(Reading &reading);

/* the option is taken, and a warning will say what does not happen */
template <Unimplemented What>
void not_implemented(Reading &reading, const Argument &argument)
{
    reading.unimplemented.words[static_cast<size_t>(What)] =
        argument.on ? argument.word : std::string_view();
}

/* ... and is taken back by a row of its own, -no-NAME=VALUE */
template <Unimplemented What>
void implemented_enough(Reading &reading, const Argument & /*argument*/)
{
    reading.unimplemented.words[static_cast<size_t>(What)] = {};
}

} // namespace command::clang
#endif
