/* msvc.cpp: the command line of cl (command/msvc.h).  A stub. */
#include "command/msvc.h"

namespace command::msvc
{

ParsedCommand parse(const CommandLine & /*line*/)
{
    ParsedCommand command;
    command.status = vroom::unimplemented(command.diagnostics,
                                          "parsing a command line of cl");
    return command;
}

void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       common::Buffer &text)
{
    /* (the message alone, until the style is written) */
    for (const vroom::Diagnostic &diagnostic : diagnostics.all()) {
        common::buffer_append(&text, diagnostic.message.data(),
                              diagnostic.message.size());
        common::buffer_append(&text, "\n", 1);
    }
}

} // namespace command::msvc
