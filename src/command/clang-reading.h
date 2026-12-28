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

#include "command-reading.h"
#include "command/clang.h"
#include "gnu-linker-reading.h"
#include "option-effects.h"

namespace command::clang
{

/* what -x says of the inputs behind it */
enum class InputLanguage : uint8_t {
    BySuffix,
    C,
    Cxx,
    Rust,
    Assembler,
    AssemblerWithPreprocessor
};

struct Reading : CommandReading {
    /* the command as a whole */
    bool cxx_program = false; /* clang++: C sources are C++ */
    vroom::Action action = vroom::Action::Link;
    std::optional<std::string_view> output; /* -o */
    InputLanguage language = InputLanguage::BySuffix;

    /* the options, by the group of the invocation they end in */
    vroom::COptions c;
    vroom::CxxOptions cxx;
    std::string_view c_standard, cxx_standard; /* the -std words; or empty */
    vroom::PreprocessorOptions preprocessor;
    List<vroom::MacroAction> macros;
    List<vroom::IncludeDirectory> directories;
    vroom::CodegenRequest codegen;
    vroom::DiagnosticOptions diagnostics;
    List<vroom::WarningChoice> warnings;
    vroom::ToolchainRequest toolchain;
    std::string_view triple;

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

    explicit Reading(ParsedCommand &to) : CommandReading(to), linker(to)
    {
    }
};

using R = Reading;
using Row = OptionRow<Reading>;

using R = Reading;
using Row = OptionRow<Reading>;

/* of several, the one that stops first holds (clang) */
template <vroom::Action Stop>
void stop_after(Reading &reading, const Argument & /*argument*/)
{
    reading.action = std::min(reading.action, Stop);
}

} // namespace command::clang
#endif
