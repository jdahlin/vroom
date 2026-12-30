/*
 * response-file.h: @FILE, a command's words in a file.
 *
 * Purpose: the step between a program's arguments and a parser: every @FILE is
 * replaced by the words in it, which can have more of them.
 * Boundary: how a dialect quotes a word, and no option.  A parser reads no file;
 * who has a command line calls this first, and gives the Files, which then
 * knows what the command depends on.
 */
#ifndef VCC_COMMAND_RESPONSE_FILE_H
#define VCC_COMMAND_RESPONSE_FILE_H

#include <string_view>

#include "command/command.h"
#include "common/vector.h"
#include "vroom/files.h"

namespace command
{

/* Adds `given` to `words`, with the files' words in place of their names.  An
   @FILE that is not there stays as it is, for the parser to refuse as an input.
   The new words are in `storage`.  The first word is the program's name */
[[nodiscard]] vroom::Status
response_files_expand(Dialect dialect,
                      common::VspanRange<const std::string_view> given,
                      vroom::Files &files, vroom::Storage &storage,
                      vroom::Diagnostics &diagnostics,
                      common::Owned<common::vector<std::string_view>> &words);

} // namespace command
#endif
