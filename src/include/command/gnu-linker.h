/*
 * gnu-linker.h: the command line of GNU ld, as lld and vlink have it.
 *
 * Purpose: a drop-in for `ld`.  A link command is an invocation like any other:
 * its inputs are all the linker's, and its toolchain adds nothing, since ld is
 * told every startup file and library.
 * The other reader of this command line is clang's: what stands behind -Wl, and
 * -Xlinker is read by the same table, in its place among clang's inputs
 * (gnu-linker-reading.h).
 * Boundary: as clang.h: compatible and nothing more.
 */
#ifndef VCC_COMMAND_GNU_LINKER_H
#define VCC_COMMAND_GNU_LINKER_H

#include "command/command.h"

namespace command::gnu_linker
{

[[nodiscard]] ParsedCommand parse(const CommandLine &line);

} // namespace command::gnu_linker
#endif
