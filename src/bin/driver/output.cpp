/* output.cpp: a command's streams and its own messages (output.h). */
#include "output.h"

#include <errno.h>
#include <string.h>

#include "port/fd.h"
#include "port/file.h"
#include "process-line.h"

namespace driver
{

using vroom::Status;

Output::Output(const Streams &the_streams, std::string_view program,
               std::string_view unnamed, command::ColorChoice color)
    : streams(the_streams)
{
    if (program.empty())
        program = unnamed;
    const size_t slash = program.find_last_of("/\\");
    if (slash != std::string_view::npos)
        program.remove_prefix(slash + 1);
    surface = {.program = program,
               .color = color == command::ColorChoice::Always ||
                        (color == command::ColorChoice::ByTerminal &&
                         port::file_is_terminal(streams.error))};
}

void Output::say(const vroom::Diagnostics &diagnostics)
{
    common::Buffer text = {};
    command::messages_print(diagnostics, surface, text);
    tell(text);
}

void Output::answer(common::Buffer &text)
{
    answer(text.p, text.n);
    common::buffer_release(&text);
}

void Output::tell(common::Buffer &text)
{
    tell(text.p, text.n);
    common::buffer_release(&text);
}

void Output::write(int stream, const void *bytes, size_t size)
{
    if (!size || port::file_write_all(stream, bytes, size))
        return;
    if (is_whole && stream != streams.error) {
        vroom::Storage storage;
        vroom::Diagnostics failure;
        failure.add(
            {.severity = vroom::Severity::Error,
             .message = storage.text_join({"write error: ", strerror(errno)})});
        say(failure);
    }
    is_whole = false;
}

void standard_input_give(vroom::Invocation &invocation, int stream)
{
    for (const vroom::Input &input : invocation.inputs) {
        const auto *source = std::get_if<vroom::SourceInput>(&input);
        if (!source || source->path != "-")
            continue;
        common::Owned<common::vector<char>> text;
        stream_read(stream, text);
        common::Owned<common::vector<vroom::GivenFile>> given;
        given.push_back({.path = "-",
                         .content = invocation.storage.text_copy(
                             {text.data(), text.size()})});
        invocation.given_files =
            invocation.storage.array_copy<vroom::GivenFile>(given);
        return;
    }
}

int exit_status(Status status)
{
    switch (status) {
    case Status::Ok:
        return 0;
    case Status::InternalError:
        return 70; /* (EX_SOFTWARE, as clang) */
    default:
        return 1;
    }
}

} // namespace driver
