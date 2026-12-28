/*
 * command.cpp: what the front ends share: which parser a dialect has, and the
 * begin, end and messages of reading a line (command-reading.h).
 */
#include "command/command.h"

#include <utility>

#include "command-reading.h"
#include "command/clang.h"
#include "command/gnu-linker.h"
#include "command/msvc.h"
#include "text.h"

namespace command
{

using vroom::Severity;

ParsedCommand parse(Dialect dialect, const CommandLine &line)
{
    switch (dialect) {
    case Dialect::Clang:
        break;
    case Dialect::Msvc:
        return msvc::parse(line);
    case Dialect::GnuLinker:
        return gnu_linker::parse(line);
    }
    return clang::parse(line);
}

void CommandReading::report(Severity severity, std::string_view id,
                            std::initializer_list<std::string_view> parts)
{
    vroom::Storage text;
    command.diagnostics.add(
        {.severity = severity, .id = id, .message = text.text_join(parts)});
}

void CommandReading::value_refuse(const Argument &argument)
{
    report(Severity::Error, "err_drv_invalid_value",
           {"invalid value '", argument.value, "' in '", argument.word, "'"});
}

void CommandReading::value_missing(std::string_view word)
{
    report(Severity::Error, "err_drv_missing_argument",
           {"argument to '", word, "' is missing (expected 1 value)"});
}

void CommandReading::unknown_refuse(std::string_view word)
{
    report(Severity::Error, "err_drv_unknown_argument",
           {"unknown argument: '", word, "'"});
}

void command_begin(ParsedCommand &command, const CommandLine &line,
                   List<std::string_view> &words)
{
    command.status = vroom::Status::Ok;
    vroom::Invocation &invocation =
        command.request.emplace<vroom::Invocation>();
    for (const std::string_view word : line.words)
        words.push_back(invocation.storage.text_copy(word));
    invocation.directory = invocation.storage.text_copy(line.directory);
    invocation.time = line.now;
    for (const EnvironmentVariable &variable : line.environment)
        if (variable.name == "SOURCE_DATE_EPOCH" &&
            !number_parse(variable.value, invocation.time))
            CommandReading(command).report(
                Severity::Error, "err_drv_invalid_value",
                {"environment variable 'SOURCE_DATE_EPOCH' ('", variable.value,
                 "') must be a number"});
}

void command_ask(const CommandReading &reading, Question question,
                 std::string_view triple)
{
    vroom::Invocation &invocation = reading.invocation;
    Query query = {.question = question,
                   .toolchain = invocation.toolchain,
                   .triple = invocation.storage.text_copy(triple),
                   .subject = reading.subject};
    query.storage = std::move(invocation.storage); /* (moves no string) */
    reading.command.request = std::move(query);
}

void command_end(ParsedCommand &command)
{
    if (!command.diagnostics.has_error())
        return;
    if (command.status == vroom::Status::Ok)
        command.status = vroom::Status::Failed;
    command.request = std::monostate();
}

} // namespace command
