/*
 * command-reading.h: what reading a command line needs in every front end.
 *
 * Purpose: the base of a front end's State: where the invocation is made and
 * how a word is refused.
 * Boundary: no option, no dialect.
 */
#ifndef VCC_COMMAND_COMMAND_READING_H
#define VCC_COMMAND_COMMAND_READING_H

#include <initializer_list>
#include <string_view>

#include "command/command.h"
#include "common/vector.h"
#include "option-table.h"

namespace command
{

template <class T> using List = common::Owned<common::vector<T>>;

struct CommandReading {
    ParsedCommand &command;
    vroom::Invocation &invocation; /* command's; its storage owns the words */

    explicit CommandReading(ParsedCommand &to)
        : command(to), invocation(*to.invocation)
    {
    }

    /* a message made of `parts`; an error ends the command after its last
       word, so that all of a line's errors are seen at once */
    void report(vroom::Severity severity, std::string_view id,
                std::initializer_list<std::string_view> parts);
    /* the option has no such value */
    void value_refuse(const Argument &argument);
    /* the option's value is not there */
    void value_missing(std::string_view word);
    void unknown_refuse(std::string_view word);
};

/* starts a command: an empty invocation that holds the line's surroundings
   (directory, clock, SOURCE_DATE_EPOCH) and a copy of its words */
void command_begin(ParsedCommand &command, const CommandLine &line,
                   List<std::string_view> &words);
/* ends it: with an error, neither an invocation nor a question is left */
void command_end(ParsedCommand &command);

} // namespace command
#endif
