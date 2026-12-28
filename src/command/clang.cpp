/* clang.cpp: the command line of clang and gcc (command/clang.h).  A stub. */
#include "command/clang.h"

namespace command::clang
{

ParsedCommand parse(const CommandLine & /*line*/)
{
    ParsedCommand command;
    command.status = vroom::unimplemented(
        command.diagnostics, "parsing a command line of clang and gcc");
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

} // namespace command::clang
