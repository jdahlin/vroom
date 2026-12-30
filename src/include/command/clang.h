/*
 * clang.h: the command line of clang and gcc.
 *
 * Purpose: a drop-in for `clang`, `clang++`, `gcc` and `g++`: their options,
 * their defaults and clang's look of a diagnostic.
 * Boundary: compatible and nothing more.  An option of vroom's own does not
 * begin here; where clang and gcc differ, clang is followed.
 */
#ifndef VCC_COMMAND_CLANG_H
#define VCC_COMMAND_CLANG_H

#include "command/command.h"
#include "common/buffer.h"
#include "vroom/plan.h"
#include "vroom/toolchain.h"

namespace command::clang
{

/* an option clang refuses is refused in its words; one that clang has and we
   do not honour is a warning, never silence */
[[nodiscard]] ParsedCommand parse(const CommandLine &line);

/* --help: the options, from the tables that parse them; --help-hidden: also
   those for vroom's own developers */
void help_print(common::Buffer &text, bool with_developer_options = false);

/* what the messages are written on, as the program found it */
struct Surface {
    std::string_view program = "clang"; /* what a message of no file is from */
    bool color = false;
};

/* of whom the messages are: a source's compile */
struct MessageOrigin {
    std::string_view directory; /* of the files that are written */
    std::string_view source;    /* as the command names it */
    common::VspanRange<const std::string_view> words; /* the command's */
    bool cxx_keywords = false;                        /* to color */
    bool c23_keywords = false;
};

/* A command's own messages, and those of its link, added to `text` as clang
   writes them: a line each, with the program's name where there is no place */
void messages_print(const vroom::Diagnostics &diagnostics,
                    const Surface &surface, common::Buffer &text);

/* A compile's, in the format and style that `presentation` has.  Writes the
   files that it asks for, and with fixes_applied changes the sources */
void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       const MessageOrigin &origin,
                       const Presentation &presentation, const Surface &surface,
                       common::Buffer &text);

/* "1 warning and 2 errors generated.", which clang says of each source */
struct Totals {
    uint32_t warnings = 0, errors = 0;
};
void totals_add(const vroom::Diagnostics &diagnostics, Totals &totals);
void totals_print(const Totals &totals, common::Buffer &text);

/* --version, and the first lines of -v.  CMake and Meson look for "clang
   version" in it */
void version_print(std::string_view triple, common::Buffer &text);
/* -MJ: the compiles as clang writes them for a compile_commands.json, an entry a
   line.  `words`: the command's own, [0] the program */
void compile_commands_print(const vroom::Plan &plan,
                            common::VspanRange<const std::string_view> words,
                            std::string_view triple, common::Buffer &text);
/* --explain: the page of a diagnostic's id (doc/diag/), also as "[id]"; empty:
   all the ids.  False: there is none of that id */
[[nodiscard]] bool explanation_print(std::string_view id, common::Buffer &text);
/* -print-targets, for who looks for a processor's name */
void targets_print(common::Buffer &text);

/* the clang whose options and macros these are: what -dumpversion prints */
inline constexpr std::string_view version_number = "23.1.6";

/* the answer to -print-search-dirs.  Its first line, where clang has the
   directories of programs it runs, is empty: vroom runs none */
void search_directories_print(const vroom::Toolchain &toolchain,
                              std::string_view resource_directory,
                              common::Buffer &text);

/* the answer to -print-runtime-dir: the resource directory's lib/TRIPLE, or
   where there is none lib/SYSTEM */
void runtime_directory_print(const vroom::ToolchainRequest &toolchain,
                             std::string_view triple, vroom::Files &files,
                             common::Buffer &text);

/* the answer to -print-file-name=NAME: its path in the first library directory
   that has it, or, as clang says it, the name alone */
void file_path_print(const vroom::Toolchain &toolchain, std::string_view name,
                     vroom::Files &files, common::Buffer &text);

/* clang refuses a command with an input that is not there, also one that a
   compile alone would not read: build systems try options that way (MSVC's
   "/option" is the name of a file).  Adds an error for each */
[[nodiscard]] vroom::Status inputs_check(const vroom::Invocation &invocation,
                                         vroom::Files &files,
                                         vroom::Diagnostics &diagnostics);

/* what -v says of a link, as the command of ld that it stands for: CMake reads
   the library directories, the libraries and the startup files from it.  There
   is no such process; of the options it has those that say what is linked */
void link_print(const vroom::Plan &plan, common::Buffer &text);

/* what -v says of a toolchain: the GCC installations, and which is used */
void toolchain_print(const vroom::Toolchain &toolchain, common::Buffer &text);

/* what -v says of a compile: where its #includes are looked for, in order.
   Build systems read this text */
void include_directories_print(const vroom::CompileJob &job,
                               common::Buffer &text);

} // namespace command::clang
#endif
