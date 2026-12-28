/*
 * command.h: what the compiler front ends have in common.
 *
 * Purpose: a front end is one compiler's manners: how its options are written,
 * what it does by default and how it prints.  Its whole work is
 *   words -> ParsedCommand, and diagnostics -> text.
 * Boundary: a front end compiles and links nothing itself, and looks for no
 * toolchain; it describes both to the library (vroom/).  The library includes
 * nothing of this directory (vtest --check layering), and one front end nothing
 * of another.
 * vbuild parses the commands of a build's edges with the same parsers.
 */
#ifndef VCC_COMMAND_COMMAND_H
#define VCC_COMMAND_COMMAND_H

#include <optional>
#include <stdint.h>
#include <string_view>

#include "common/span.h"
#include "vroom/diagnostic.h"
#include "vroom/invocation.h"

namespace command
{

/* which compiler's command line */
enum class Dialect : uint8_t { Clang, Msvc };

struct EnvironmentVariable {
    std::string_view name, value;
};

/* All a parser may know: it asks the process for nothing, so a command of
   another directory or environment (vbuild's) is parsed the same way */
struct CommandLine {
    common::VspanRange<const std::string_view> words; /* [0]: the program */
    common::VspanRange<const EnvironmentVariable> environment;
    std::string_view directory; /* absolute; what relative paths start from */
    std::string_view default_target; /* a triple, when no option names one */
    std::string_view resource_directory; /* vroom's own headers */
    int64_t now = 0;                     /* seconds since 1970 */
};

/* a question a command asks in place of a compile */
enum class Question : uint8_t {
    Help,
    Version,
    Target,
    SearchDirectories,
    ResourceDirectory
};

/* What a command line said.  Ok with exactly one of the two, or a status with
   diagnostics that say why.  An Ok one can have warnings.  Owns everything it holds */
struct ParsedCommand {
    vroom::Status status = vroom::Status::Failed;
    vroom::Diagnostics diagnostics;
    std::optional<vroom::Invocation> invocation;
    std::optional<Question> question;
    bool print_jobs = false; /* -v, -###: show what is run */
    bool run_jobs = true;    /* false: -### */
};

/* parses by the dialect's own parser */
[[nodiscard]] ParsedCommand parse(Dialect dialect, const CommandLine &line);

} // namespace command
#endif
