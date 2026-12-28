/* command.cpp: a command line to its dialect's parser (command/command.h). */
#include "command/clang.h"
#include "command/msvc.h"

namespace command
{

ParsedCommand parse(Dialect dialect, const CommandLine &line)
{
    if (dialect == Dialect::Msvc)
        return msvc::parse(line);
    return clang::parse(line);
}

} // namespace command
