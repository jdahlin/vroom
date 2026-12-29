/*
 * v++2.cpp: vcc2 and v++2, the drop-ins for clang and clang++ on the library.
 *
 * Purpose: one command, begun and ended by this process:
 *   the process's words -> response files -> clang's parser
 *     -> Session::prepare and run -> clang's text on the two streams, a status
 * Boundary: nothing here knows an option, a path of a toolchain or a target.
 * What a command means is command/clang's, what it does is vroom/'s; what is
 * wrong with either is repaired there.  Beside v++, which it is to replace.
 */
#include <array>
#include <stdio.h>

#include "command/clang.h"
#include "command/response-file.h"
#include "ld/usage.h"
#include "port/clock.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/resources.h"
#include "process-line.h"
#include "vroom/session.h"

namespace
{

using vroom::Status;

constexpr int standard_output = 1, standard_error = 2;

/* what the command has to say, and where it says it */
class Console
{
  public:
    Console(std::string_view program_path,
            const command::Presentation &presentation)
        : look(presentation)
    {
        const size_t slash = program_path.find_last_of("/\\");
        if (slash != std::string_view::npos)
            program_path.remove_prefix(slash + 1);
        surface = {.program = program_path,
                   .color = look.color == command::ColorChoice::Always ||
                            (look.color == command::ColorChoice::ByTerminal &&
                             port::file_is_terminal(standard_error))};
    }

    void say(const vroom::Diagnostics &diagnostics)
    {
        common::Buffer text = {};
        command::clang::diagnostics_print(diagnostics, look, surface, text);
        write(standard_error, text);
    }
    void time_say(double seconds)
    {
        std::array<char, 64> line = {};
        const int size =
            snprintf(line.data(), line.size(), ": %.1f ms\n", seconds * 1e3);
        common::Buffer text = {};
        common::buffer_append(&text, surface.program);
        common::buffer_append(&text, line.data(), static_cast<size_t>(size));
        write(standard_error, text);
    }
    /* of a source: with how many there were */
    void say_all(const vroom::Diagnostics &diagnostics)
    {
        say(diagnostics);
        command::clang::Totals totals;
        command::clang::totals_add(diagnostics, totals);
        common::Buffer text = {};
        command::clang::totals_print(totals, text);
        write(standard_error, text);
    }
    void write(int stream, common::Buffer &text)
    {
        write(stream, text.p, text.n);
        common::buffer_release(&text);
    }
    void write(int stream, const void *bytes, size_t size)
    {
        if (size && !port::file_write_all(stream, bytes, size))
            is_whole = false;
    }
    /* false: a stream took not all (a full disk, a closed pipe) */
    bool all_written() const
    {
        return is_whole;
    }

  private:
    const command::Presentation &look;
    command::clang::Surface surface;
    bool is_whole = true;
};

void compiled(void *context, const vroom::CompileJob & /*job*/,
              const vroom::CompileResult &result)
{
    auto &console = *static_cast<Console *>(context);
    console.say_all(result.diagnostics);
    console.write(standard_output, result.listing.data(),
                  result.listing.size());
}

/* a compile with no link behind it: its text has nowhere else to go */
void compiled_to_output(void *context, const vroom::CompileJob &job,
                        const vroom::CompileResult &result)
{
    compiled(context, job, result);
    static_cast<Console *>(context)->write(
        standard_output, result.output.data(), result.output.size());
}

void linked(void *context, const vroom::LinkJob & /*job*/,
            const vroom::LinkResult &result)
{
    auto &console = *static_cast<Console *>(context);
    console.say(result.diagnostics);
    console.write(standard_output, result.listing.data(),
                  result.listing.size());
}

void line_add(common::Buffer &text, std::string_view line)
{
    common::buffer_append(&text, line.data(), line.size());
    common::buffer_append(&text, "\n", 1);
}

Status answer(const command::Query &query, std::string_view directory,
              Console &console)
{
    common::Buffer text = {};
    Status status = Status::Ok;
    vroom::Diagnostics diagnostics;
    switch (query.question) {
    case command::Question::Help:
    case command::Question::DeveloperHelp:
        command::clang::help_print(text, query.question ==
                                             command::Question::DeveloperHelp);
        break;
    case command::Question::Version:
        command::clang::version_print(query.triple, text);
        break;
    case command::Question::VersionNumber:
        line_add(text, command::clang::version_number);
        break;
    case command::Question::LinkerHelp:
        common::buffer_string_append(&text, ld::help_text);
        break;
    case command::Question::LinkerVersion:
        common::buffer_string_append(&text, ld::version_text);
        break;
    case command::Question::Target:
        line_add(text, query.triple);
        break;
    case command::Question::ResourceDirectory:
        line_add(text, query.toolchain.resource_directory);
        break;
    case command::Question::ProgramPath:
        /* (clang's answer for a tool it does not find: vroom has none of its
           own to run) */
        line_add(text, query.subject);
        break;
    case command::Question::FilePath:
    case command::Question::SearchDirectories: {
        vroom::Files files({.directory = directory});
        const vroom::Result<vroom::Toolchain> found =
            vroom::toolchain_find(query.toolchain, files);
        console.say(found.diagnostics);
        status = found.status;
        if (status != Status::Ok)
            break;
        if (query.question == command::Question::FilePath)
            command::clang::file_path_print(found.value, query.subject, files,
                                            text);
        else
            command::clang::search_directories_print(
                found.value, query.toolchain.resource_directory, text);
        break;
    }
    case command::Question::Targets:
        status = vroom::unimplemented(diagnostics, "listing the targets");
        break;
    case command::Question::Explanation:
        status = vroom::unimplemented(diagnostics, "explaining a diagnostic");
        break;
    case command::Question::CxxInspectionHelp:
        status = vroom::unimplemented(diagnostics,
                                      "listing the C++ front end's outputs");
        break;
    }
    console.say(diagnostics);
    console.write(standard_output, text);
    return status;
}

/* -v and -###: what was found, and where the sources' headers are looked for */
void jobs_show(const vroom::PreparedCommand &prepared, std::string_view triple,
               Console &console)
{
    common::Buffer text = {};
    command::clang::version_print(triple, text);
    command::clang::toolchain_print(*prepared.toolchain, text);
    for (const vroom::CompileJob &job : prepared.plan.compiles)
        command::clang::include_directories_print(job, text);
    command::clang::link_print(prepared.plan, text);
    console.write(standard_error, text);
}

/* "-" is a given file, which this process has on its standard input */
void standard_input_give(vroom::Invocation &invocation)
{
    for (const vroom::Input &input : invocation.inputs) {
        const auto *source = std::get_if<vroom::SourceInput>(&input);
        if (!source || source->path != "-")
            continue;
        common::Owned<common::vector<char>> text;
        vxx2::standard_input_read(text);
        common::Owned<common::vector<vroom::GivenFile>> given;
        given.push_back({.path = "-",
                         .content = invocation.storage.text_copy(
                             {text.data(), text.size()})});
        invocation.given_files =
            invocation.storage.array_copy<vroom::GivenFile>(given);
        return;
    }
}

Status command_run(command::ParsedCommand &parsed, std::string_view triple,
                   vroom::Files &files, Console &console)
{
    vroom::Invocation &invocation = *parsed.invocation();
    vroom::Diagnostics absent;
    const Status inputs =
        command::clang::inputs_check(invocation, files, absent);
    console.say(absent);
    if (inputs != Status::Ok)
        return inputs;
    standard_input_give(invocation);
    vroom::Session session(
        {.one_command = true, .job_threads = parsed.threads});
    const vroom::Result<vroom::PreparedCommand> prepared =
        session.prepare(std::move(invocation));
    console.say(prepared.diagnostics);
    if (prepared.status != Status::Ok)
        return prepared.status;
    if (parsed.print_jobs)
        jobs_show(prepared.value, triple, console);
    if (!parsed.run_jobs)
        return Status::Ok;
    return session.run(
        prepared.value,
        {.context = &console,
         .compiled = prepared.value.plan.link ? compiled : compiled_to_output,
         .linked = linked});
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

int program_run(int count, char **arguments)
{
    vxx2::ProcessLine process;
    vxx2::process_line_read(count, arguments, process);
    vroom::Files files({.directory = process.line.directory});
    vroom::Diagnostics diagnostics;
    common::Owned<common::vector<std::string_view>> words;
    const double start = port::clock_seconds();
    const Status expanded = command::response_files_expand(
        command::Dialect::Clang, process.words, files, process.storage,
        diagnostics, words);
    const std::string_view program = count ? arguments[0] : "vcc2";
    if (expanded != Status::Ok) {
        const command::Presentation plain;
        Console(program, plain).say(diagnostics);
        return exit_status(expanded);
    }
    process.line.words = words;

    command::ParsedCommand parsed = command::clang::parse(process.line);
    Console console(program, parsed.presentation);
    console.say(parsed.diagnostics);
    Status status = parsed.status;
    if (status == Status::Ok && parsed.query())
        status = answer(*parsed.query(), process.line.directory, console);
    else if (status == Status::Ok)
        status =
            command_run(parsed, process.line.default_target, files, console);
    if (parsed.show_time)
        console.time_say(port::clock_seconds() - start);
    if (status == Status::Ok && !console.all_written())
        status = Status::SystemFailed;
    return exit_status(status);
}

} // namespace

int main(int count, char **arguments)
{
    /* (a deep expression nests as deep in the compiler) */
    port::stack_limit_raise(16u << 20);
    return program_run(count, arguments);
}
