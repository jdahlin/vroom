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

/* `diagnostics` as clang prints them, added to `text` */
void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       common::Buffer &text);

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
