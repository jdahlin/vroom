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

/* `diagnostics` as clang prints them, added to `text`.  Of `presentation` only
   source_lines counts yet: text in clang's style is all there is */
void diagnostics_print(const vroom::Diagnostics &diagnostics,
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
/* the clang whose options and macros these are: what -dumpversion prints */
inline constexpr std::string_view version_number = "23.1.6";

/* the answer to -print-search-dirs.  Its first line, where clang has the
   directories of programs it runs, is empty: vroom runs none */
void search_directories_print(const vroom::Toolchain &toolchain,
                              std::string_view resource_directory,
                              common::Buffer &text);

/* what -v says of a toolchain: the GCC installations, and which is used */
void toolchain_print(const vroom::Toolchain &toolchain, common::Buffer &text);

/* what -v says of a compile: where its #includes are looked for, in order.
   Build systems read this text */
void include_directories_print(const vroom::CompileJob &job,
                               common::Buffer &text);

} // namespace command::clang
#endif
