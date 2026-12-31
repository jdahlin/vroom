/*
 * process-line.h: this process as a command line.
 *
 * Purpose: all that a front end's parser wants to know (command::CommandLine),
 * asked of the process in one place: arguments, environment, directory, clock,
 * registry, and what this build of vroom takes for its own target and headers.
 * Boundary: facts.  Which variable means what, and what @FILE is, the front
 * ends know.  vbuild has its commands from a graph and uses none of this.
 */
#ifndef VCC_BIN_DRIVER_PROCESS_LINE_H
#define VCC_BIN_DRIVER_PROCESS_LINE_H

#include "command/command.h"
#include "common/vector.h"
#include "vroom/storage.h"

namespace driver
{

/* what a CommandLine's spans point to, which must outlive it */
struct ProcessLine {
    vroom::Storage storage;
    common::Owned<common::vector<std::string_view>> words;
    common::Owned<common::vector<command::EnvironmentVariable>> environment;
    command::CommandLine line;
};
void process_line_read(int count, char **arguments, ProcessLine &to);

/* all of a stream, standard input */
void stream_read(int stream, common::Owned<common::vector<char>> &text);

} // namespace driver
#endif
