/*
 * msvc.h: the command line of Microsoft's cl.
 *
 * Purpose: a drop-in for `cl.exe`: /options, the CL variable, .obj names, and
 * diagnostics that Visual Studio and MSBuild can read.
 * Boundary: as clang.h: compatible and nothing more.  It says "Microsoft ABI"
 * to the library, never "this came from cl"; clang's --target=...-windows-msvc
 * says the same.
 */
#ifndef VCC_COMMAND_MSVC_H
#define VCC_COMMAND_MSVC_H

#include "command/command.h"
#include "common/buffer.h"

namespace command::msvc
{

[[nodiscard]] ParsedCommand parse(const CommandLine &line);

/* `diagnostics` as cl prints them, added to `text` */
void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       common::Buffer &text);

} // namespace command::msvc
#endif
