/*
 * rustc.h: the command line of rustc.
 *
 * Purpose: a drop-in for `rustc` as cargo and build scripts use it: its options,
 * its answers, the files it writes and its messages, also as JSON.
 *   words -> parse -> Command
 *     -> its questions: answers_print
 *     -> crates_find: the crates it uses, from the records that earlier commands
 *        wrote (crate-record.h), and with them the whole invocation
 * Boundary: as command.h's.  A library is recorded, and compiled for its
 * object alone: the program that uses it reads its source (doc/PLAN-rust.md, "cargo").
 */
#ifndef VCC_COMMAND_RUSTC_H
#define VCC_COMMAND_RUSTC_H

#include <stdint.h>
#include <string_view>

#include "command/command.h"
#include "command/crate-record.h"
#include "command/messages.h"
#include "common/buffer.h"
#include "common/vector.h"
#include "vroom/files.h"

namespace command::rustc
{

/* the Rust whose place this takes */
inline constexpr std::string_view version_number = "1.101.0";

enum class Question : uint8_t {
    Help,
    Version,
    VerboseVersion,
    FileNames,
    CrateName,
    Sysroot,
    TargetLibraries,
    HostTriple,
    Targets,
    Conditions,
    SplitDebugInformation,
    NativeLibraries
};

enum class CrateType : uint8_t {
    Program,
    Library,
    ProceduralMacros,
    DynamicLibrary, /* dylib, cdylib */
    StaticLibrary
};

/* the files of a command, by --emit; empty: not asked for */
struct Outputs {
    std::string_view program; /* or the tests', or the macros' */
    std::string_view library;
    std::string_view metadata;
    std::string_view dependencies;
};

/* one line for cargo when a file is there: "artifact" */
struct JsonLook {
    bool is_on = false;
    bool artifacts = false;
    bool rendered_in_color = false;
    bool rendered_short = false;
};

/* Rust's library, as the options have it */
struct LibraryPlaces {
    bool is_left_out = false; /* -Zno-library */
    std::string_view sysroot, image, object;
};

struct Command {
    ParsedCommand parsed;
    common::Owned<common::vector<Question>> questions; /* in order */
    common::Owned<common::vector<CrateType>> types;
    Crate crate;
    Outputs outputs;
    LibraryPlaces library;
    JsonLook json;
    /* its lints are off (--cap-lints allow): somebody else's crate, which is
       looked at when a program uses it */
    bool is_foreign = false;
    /* -C link-arg, and whether the program needs no shared library */
    common::VspanRange<const std::string_view> link_arguments;
    bool links_statically = false;
    std::string_view host; /* a triple */

    /* the library's file has an object (it needs Rust's library as one, too) */
    bool makes_object() const
    {
        return !outputs.library.empty() && !library.object.empty();
    }
    /* false: the crate is only recorded */
    bool is_compiled() const
    {
        return !is_foreign || makes_object() || types.empty() ||
               types[0] != CrateType::Library || !outputs.program.empty() ||
               crate.source == "-";
    }
};

[[nodiscard]] Command parse(const CommandLine &line);

/* completes `parsed.invocation()`.  Not Ok: the diagnostics, these or the
   command's own, say why */
[[nodiscard]] vroom::Status crates_find(Command &command, vroom::Files &files,
                                        vroom::Diagnostics &diagnostics);

/* The variables of `environment` that the crate's compile can ask for: cargo's,
   and those that its sources name.  `read`: the files of a compile that was
   done; none: those beside the crate's root.  Sets crate.variables */
void variables_find(Command &command,
                    common::VspanRange<const EnvironmentVariable> environment,
                    common::VspanRange<const std::string_view> read,
                    vroom::Files &files);

[[nodiscard]] vroom::Status answers_print(const Command &command,
                                          vroom::Diagnostics &diagnostics,
                                          common::Buffer &text);

/* whether the file is Rust's own library, which changes with the compiler */
[[nodiscard]] bool is_library_file(const Command &command,
                                   std::string_view path);

/* make's rules for the files read, with the variables as cargo reads them */
void dependencies_print(const Command &command,
                        common::VspanRange<const std::string_view> read,
                        common::Buffer &text);

/* a line of JSON for each diagnostic, as rustc's --error-format=json */
void json_diagnostics_print(const vroom::Diagnostics &diagnostics,
                            const MessageOrigin &origin, const JsonLook &look,
                            std::string_view program, common::Buffer &text);
void json_artifact_print(std::string_view path, std::string_view kind,
                         common::Buffer &text);

} // namespace command::rustc
#endif
