/*
 * program.cpp: one command of clang's or clang++'s, carried out (program.h).
 *
 *   words -> response files -> clang's parser -> Session::prepare and run
 *     -> clang's text on the two streams, a status
 */
#include "program.h"

#include <array>
#include <stdio.h>

#include "command/clang.h"
#include "command/response-file.h"
#include "debug-bundle.h"
#include "frontend/cplusplus/compile.h"
#include "ld/usage.h"
#include "port/clock.h"
#include "port/fd.h"
#include "port/file.h"
#include "process-line.h"
#include "vroom/session.h"

namespace
{

using vroom::Status;

/* what the command has to say, and where it says it */
class Console
{
  public:
    Console(common::VspanRange<const std::string_view> given,
            const command::Presentation &presentation,
            const vxx::Streams &the_streams)
        : streams(the_streams), look(presentation), words(given)
    {
        std::string_view program_path = given.empty() ? "vcc" : given[0];
        const size_t slash = program_path.find_last_of("/\\");
        if (slash != std::string_view::npos)
            program_path.remove_prefix(slash + 1);
        surface = {.program = program_path,
                   .color = look.color == command::ColorChoice::Always ||
                            (look.color == command::ColorChoice::ByTerminal &&
                             port::file_is_terminal(streams.error))};
    }

    void say(const vroom::Diagnostics &diagnostics)
    {
        common::Buffer text = {};
        command::clang::messages_print(diagnostics, surface, text);
        write(streams.error, text);
    }
    void time_say(double seconds)
    {
        std::array<char, 64> line = {};
        const int size =
            snprintf(line.data(), line.size(), ": %.1f ms\n", seconds * 1e3);
        common::Buffer text = {};
        common::buffer_append(&text, surface.program);
        common::buffer_append(&text, line.data(), static_cast<size_t>(size));
        write(streams.error, text);
    }
    /* of a source: with how many there were, which no program reads and
       rustc does not say */
    void say_all(const vroom::Diagnostics &diagnostics,
                 const vroom::CompileJob &job)
    {
        const vroom::LanguageOptions &language = job.source.language;
        command::clang::MessageOrigin origin = {.directory =
                                                    job.place.directory,
                                                .source = job.source.path,
                                                .words = words};
        origin.cxx_keywords =
            std::holds_alternative<vroom::CxxOptions>(language);
        if (const auto *c = std::get_if<vroom::COptions>(&language))
            origin.c23_keywords = c->standard >= vroom::CStandard::C23;
        common::Buffer text = {};
        command::clang::diagnostics_print(diagnostics, origin, look, surface,
                                          text);
        if (look.format == command::DiagnosticFormat::Text &&
            !std::holds_alternative<vroom::RustOptions>(language)) {
            command::clang::Totals totals;
            command::clang::totals_add(diagnostics, totals);
            command::clang::totals_print(totals, text);
            if (const std::string_view note = diagnostics.closing_note();
                !note.empty()) {
                vroom::Diagnostics last;
                last.add({.severity = vroom::Severity::Note, .message = note});
                command::clang::messages_print(last, surface, text);
            }
        }
        write(streams.error, text);
    }
    void write(int stream, common::Buffer &text)
    {
        write(stream, text.p, text.n);
        common::buffer_release(&text);
    }
    void write(int stream, const void *bytes, size_t size)
    {
        if (!size || port::file_write_all(stream, bytes, size))
            return;
        if (is_whole && stream != streams.error) {
            vroom::Storage storage;
            vroom::Diagnostics failure;
            failure.add({.severity = vroom::Severity::Error,
                         .message = storage.text_join(
                             {"write error: ", strerror(errno)})});
            say(failure);
        }
        is_whole = false;
    }
    void answer(common::Buffer &text)
    {
        write(streams.output, text);
    }
    void answer(const void *bytes, size_t size)
    {
        write(streams.output, bytes, size);
    }
    void tell(const void *bytes, size_t size)
    {
        write(streams.error, bytes, size);
    }
    void tell(common::Buffer &text)
    {
        write(streams.error, text);
    }
    common::VspanRange<const std::string_view> given() const
    {
        return words;
    }
    /* false: a stream took not all (a full disk, a closed pipe) */
    bool all_written() const
    {
        return is_whole;
    }

  private:
    vxx::Streams streams;
    const command::Presentation &look;
    common::VspanRange<const std::string_view> words;
    command::clang::Surface surface;
    bool is_whole = true;
};

void compiled(void *context, const vroom::CompileJob &job,
              const vroom::CompileResult &result)
{
    auto &console = *static_cast<Console *>(context);
    console.say_all(result.diagnostics, job);
    console.tell(result.listing.data(), result.listing.size());
}

/* a compile with no link behind it: its text has nowhere else to go */
void compiled_to_output(void *context, const vroom::CompileJob &job,
                        const vroom::CompileResult &result)
{
    compiled(context, job, result);
    static_cast<Console *>(context)->answer(result.output.data(),
                                            result.output.size());
}

void linked(void *context, const vroom::LinkJob & /*job*/,
            const vroom::LinkResult &result)
{
    auto &console = *static_cast<Console *>(context);
    console.say(result.diagnostics);
    console.answer(result.listing.data(), result.listing.size());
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
    case command::Question::RuntimeDirectory: {
        vroom::Files files({.directory = directory});
        command::clang::runtime_directory_print(query.toolchain, query.triple,
                                                files, text);
        break;
    }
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
        command::clang::targets_print(text);
        break;
    case command::Question::Explanation:
        if (command::clang::explanation_print(query.subject, text))
            break;
        status = Status::Failed;
        diagnostics.add({.severity = vroom::Severity::Error,
                         .id = "explanation",
                         .message = "there is no explanation of that id "
                                    "(--explain= lists those there are)"});
        break;
    case command::Question::CxxInspectionHelp:
        cplusplus::outputs_help_print(text);
        break;
    }
    console.say(diagnostics);
    if (query.is_told)
        console.tell(text);
    else
        console.answer(text);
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
    console.tell(text);
}

/* -MJ, behind what is in the file already */
bool commands_write(const vroom::Plan &plan, std::string_view path,
                    std::string_view triple, std::string_view directory,
                    Console &console)
{
    common::Buffer text = {};
    vroom::Storage storage;
    command::clang::compile_commands_print(plan, console.given(), triple, text);
    const int file = port::file_append(
        storage.text_join({path.starts_with('/') ? "" : directory, "/", path})
            .data());
    const bool is_written =
        file >= 0 && port::file_write_all(file, text.p, text.n);
    if (file >= 0)
        port::file_close(file);
    common::buffer_release(&text);
    if (is_written)
        return true;
    vroom::Diagnostics diagnostics;
    diagnostics.add(
        {.severity = vroom::Severity::Error,
         .id = "err_drv_compilationdatabase",
         .message = storage.text_join({"cannot write the file '", path, "'"})});
    console.say(diagnostics);
    return false;
}

/* "-" is a given file, which this process has on its standard input */
void standard_input_give(vroom::Invocation &invocation, int stream)
{
    for (const vroom::Input &input : invocation.inputs) {
        const auto *source = std::get_if<vroom::SourceInput>(&input);
        if (!source || source->path != "-")
            continue;
        common::Owned<common::vector<char>> text;
        vxx::stream_read(stream, text);
        common::Owned<common::vector<vroom::GivenFile>> given;
        given.push_back({.path = "-",
                         .content = invocation.storage.text_copy(
                             {text.data(), text.size()})});
        invocation.given_files =
            invocation.storage.array_copy<vroom::GivenFile>(given);
        return;
    }
}

Status command_run(command::ParsedCommand &parsed, vroom::Session &session,
                   const vxx::Streams &streams, Console &console)
{
    vroom::Invocation &invocation = *parsed.invocation();
    /* (-working-directory may have changed it) */
    vroom::Storage storage;
    const std::string_view directory = storage.text_copy(invocation.directory);
    vroom::Files files({.directory = directory});
    vroom::Diagnostics absent;
    const Status inputs =
        command::clang::inputs_check(invocation, files, absent);
    console.say(absent);
    if (inputs != Status::Ok)
        return inputs;
    standard_input_give(invocation, streams.input);
    vxx::DebugBundle bundle; /* (the plan points to its names) */
    vroom::Result<vroom::PreparedCommand> prepared =
        session.prepare(std::move(invocation));
    console.say(prepared.diagnostics);
    if (prepared.status != Status::Ok)
        return prepared.status;
    if (parsed.print_jobs)
        jobs_show(prepared.value, parsed.triple, console);
    if (!parsed.commands_path.empty() &&
        !commands_write(prepared.value.plan, parsed.commands_path,
                        parsed.triple, directory, console))
        return Status::SystemFailed;
    if (!parsed.run_jobs)
        return Status::Ok;
    vroom::Diagnostics about_bundle;
    bundle.objects_place(prepared.value.plan, about_bundle);
    const Status status = session.run(
        prepared.value,
        {.context = &console,
         .compiled = prepared.value.plan.link ? compiled : compiled_to_output,
         .linked = linked});
    if (status == Status::Ok)
        bundle.collect(prepared.value.plan, streams.error, about_bundle);
    console.say(about_bundle);
    return status;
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

} // namespace

namespace vxx
{

int program_run(const command::CommandLine &line, const Runner &runner)
{
    const Streams &streams = runner.streams;
    vroom::Files files({.directory = line.directory});
    vroom::Diagnostics diagnostics;
    vroom::Storage storage;
    common::Owned<common::vector<std::string_view>> words;
    const double start = port::clock_seconds();
    const Status expanded =
        command::response_files_expand(command::Dialect::Clang, line.words,
                                       files, storage, diagnostics, words);
    if (expanded != Status::Ok) {
        const command::Presentation plain;
        Console(line.words, plain, streams).say(diagnostics);
        return exit_status(expanded);
    }
    command::CommandLine whole = line;
    whole.words = words;

    command::ParsedCommand parsed = command::clang::parse(whole);
    Console console(whole.words, parsed.presentation, streams);
    console.say(parsed.diagnostics);
    Status status = parsed.status;
    if (status == Status::Ok && parsed.query()) {
        status = answer(*parsed.query(), line.directory, console);
    } else if (status == Status::Ok && runner.shared && !parsed.threads) {
        status = command_run(parsed, *runner.shared, streams, console);
    } else if (status == Status::Ok) {
        vroom::Session session({.one_command = runner.process_ends,
                                .job_threads = parsed.threads});
        status = command_run(parsed, session, streams, console);
    }
    if (parsed.show_time)
        console.time_say(port::clock_seconds() - start);
    if (status == Status::Ok && !console.all_written())
        status = Status::SystemFailed;
    return exit_status(status);
}

} // namespace vxx
