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

#include <stdint.h>
#include <string_view>
#include <variant>

#include "command/presentation.h"
#include "common/span.h"
#include "vroom/diagnostic.h"
#include "vroom/host-processor.h"
#include "vroom/invocation.h"

namespace command
{

/* whose command line */
enum class Dialect : uint8_t { Clang, Msvc, GnuLinker };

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
    std::string_view cxx_directory;      /* ... and its C++ library */
    std::string_view cxx_runtime;        /* ... and that library's archive */
    /* the registry's answer, of vroom::windows_places_find; what INCLUDE, LIB
       and ProgramFiles say is added from `environment` */
    vroom::WindowsPlaces windows;
    /* asked for "native" alone; null: there is no answer */
    vroom::HostProcessor (*host_processor)(vroom::Storage &) = nullptr;
    int64_t now = 0; /* seconds since 1970 */
};

/* a question a command asks in place of a compile */
enum class Question : uint8_t {
    Help,
    DeveloperHelp, /* with the options for vroom's own developers */
    Version,
    VersionNumber, /* of the clang whose place this takes, alone */
    LinkerHelp,    /* asked of the linker, through a compiler's command */
    LinkerVersion,
    Target,
    Targets,           /* all there are */
    Explanation,       /* of the diagnostic Query::subject */
    CxxInspectionHelp, /* the outputs of vroom::CxxInspection */
    SearchDirectories,
    ProgramPath, /* of the tool Query::subject */
    FilePath,    /* of Query::subject in the library directories */
    ResourceDirectory,
    RuntimeDirectory /* where the target's compiler runtime is */
};

/* A question with what its answer follows from: the command's options hold for
   it too (--target=T -print-search-dirs).  Owns everything it holds */
struct Query {
    vroom::Storage storage;
    Question question = Question::Help;
    /* what toolchain_find is asked, to answer SearchDirectories and
       ResourceDirectory */
    vroom::ToolchainRequest toolchain;
    /* as the command has it, known or not; `toolchain` has the default target
       in place of an unknown one */
    std::string_view triple;
    /* of Explanation: the diagnostic's id; of the paths: the name */
    std::string_view subject;
    /* the answer is a message, not the output: -v, without an input */
    bool is_told = false;
};

/* What a command line said.  Ok with an invocation or a query, or a status with
   diagnostics that say why there is neither.  An Ok one can have warnings.
   Owns everything it holds */
struct ParsedCommand {
    vroom::Status status = vroom::Status::Failed;
    vroom::Diagnostics diagnostics;
    std::variant<std::monostate, vroom::Invocation, Query> request;
    Presentation presentation;
    bool print_jobs = false; /* -v, -###: show what is run */
    bool run_jobs = true;    /* false: -### */
    bool show_time = false;  /* what the command took */
    uint32_t threads = 0;    /* that one job may use; 0: the session's choice */
    /* takes the command as a part of a compile_commands.json; or empty */
    std::string_view commands_path;
    /* where vroom's C++ library is kept analysed (vroom/header-image.h), or
       empty: nowhere */
    std::string_view image_directory;
    bool is_image_told = false; /* ... and why a compile goes without */
    bool is_image_missed = false;
    std::string_view triple; /* the target's, as the command has it */
    /* -include's, but those behind -Xclang: clang looks for a precompiled
       header beside the others alone */
    common::Owned<common::vector<std::string_view>> first_headers;
    vroom::Storage storage; /* of the paths and the triple */

    /* null: it is none */
    const vroom::Invocation *invocation() const
    {
        return std::get_if<vroom::Invocation>(&request);
    }
    vroom::Invocation *invocation()
    {
        return std::get_if<vroom::Invocation>(&request);
    }
    const Query *query() const
    {
        return std::get_if<Query>(&request);
    }
};

/* parses by the dialect's own parser */
[[nodiscard]] ParsedCommand parse(Dialect dialect, const CommandLine &line);

} // namespace command
#endif
