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

struct Reading : CommandReading {
    /* the command as a whole */
    bool cxx_program = false; /* clang++: C sources are C++ */
    vroom::Action action = vroom::Action::Link;
    std::optional<std::string_view> output; /* -o */
    InputLanguage language;                 /* -x */
    bool precompiles = false; /* -emit-pch: each source as a header is */

    /* the options, by the group of the invocation they end in */
    vroom::CFamilyOptions family; /* for `c` and `cxx`, whose own is unused */
    vroom::COptions c;
    vroom::CxxOptions cxx;
    vroom::RustOptions rust;
    List<std::string_view> rust_conditions, rust_attributes;
    List<vroom::RustExternal> rust_externals;
    List<vroom::RustLint> rust_lints;
    vroom::AssemblerOptions assembler;
    std::string_view c_standard, cxx_standard; /* the -std words; or empty */
    vroom::PreprocessorOptions preprocessor;
    List<vroom::MacroAction> macros;
    List<vroom::IncludeDirectory> directories;
    List<std::string_view> embed_directories;
    List<vroom::PathPrefix> shown_prefixes;
    vroom::PrecompiledHeader precompiled;
    vroom::CodegenRequest codegen; /* its `settings` are the next ones */
    vroom::CodegenSettings settings;
    vroom::FloatOptions floating;
    vroom::DebugOptions debug;
    vroom::StackGuard stack_guard;
    vroom::BranchProtection branches;
    List<std::string_view> builtins_disabled;
    UnimplementedOptions unimplemented;
    List<std::string_view> ignored_optimizations; /* as written */
    List<std::string_view> unused_words;          /* the same */
    vroom::DiagnosticOptions diagnostics;
    List<vroom::WarningChoice> warnings;
    vroom::TokenInspection tokens;
    vroom::CxxInspection cxx_inspection;
    vroom::VirInspection vir;
    vroom::InspectionOptions inspection; /* but for those three */
    Presentation presentation;           /* its strings are the invocation's */
    bool unused_quiet = false;           /* -Qunused-arguments */
    vroom::ToolchainRequest toolchain;
    std::string_view triple;
    List<std::string_view> cpu_features;
    std::string_view x86_word; /* an option that only x86-64 has */

    /* -M and its family */
    bool dependencies_only = false; /* -M, -MM */
    bool depfile_wanted = false;    /* -MD, -MMD */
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

/* the option is taken, and a warning will say what does not happen */
template <Unimplemented What>
void not_implemented(Reading &reading, const Argument &argument)
{
    reading.unimplemented.words[static_cast<size_t>(What)] =
        argument.on ? argument.word : std::string_view();
}

} // namespace command::clang
#endif
