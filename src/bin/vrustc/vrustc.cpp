/*
 * vrustc.cpp: the drop-in for rustc, for cargo's RUSTC and for people.
 *
 *   words -> response files -> rustc's parser -> answers, or
 *     the crates found -> Session::prepare and run -> messages
 *     -> the crate's record, what it depends on -> what cargo is told
 *
 * Boundary: as v++'s: it asks the process and writes; what words mean is
 * command/rustc.h's, and the library compiles.
 */
#include <array>
#include <errno.h>
#include <string.h>
#include <utility>

#include "../driver/output.h"
#include "../driver/process-line.h"
#include "command/response-file.h"
#include "command/rustc.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/resources.h"
#include "vroom/session.h"

namespace
{

namespace rustc = command::rustc;
using vroom::Status;

/* one command */
class Compiler : public driver::Output
{
  public:
    Compiler(const command::CommandLine &the_line, rustc::Command &the_command)
        : Output({}, the_line.words.empty() ? "" : the_line.words[0], "vrustc",
                 the_command.parsed.presentation.color),
          line(the_line), command(the_command)
    {
    }

    Status run();

  private:
    static void compiled(void *context, const vroom::CompileJob &job,
                         const vroom::CompileResult &result);
    static void linked(void *context, const vroom::LinkJob &job,
                       const vroom::LinkResult &result);

    void explain(const vroom::Diagnostics &diagnostics,
                 const command::MessageOrigin &origin);
    Status compile(vroom::Files &files);
    Status results_write(vroom::Files &files);
    Status library_write(const common::Buffer &record);
    Status write_file(std::string_view path, const common::Buffer &text);
    void announce(std::string_view path, std::string_view kind);

    const command::CommandLine &line;
    rustc::Command &command;
    vroom::Storage storage;
    common::Owned<common::vector<std::string_view>>
        read; /* the compile's files */
    /* a library's, or empty */
    common::Owned<common::vector<uint8_t>> object, macro_answers;
};

} // namespace

void Compiler::explain(const vroom::Diagnostics &diagnostics,
                       const command::MessageOrigin &origin)
{
    common::Buffer text = {};
    if (command.json.is_on)
        rustc::json_diagnostics_print(diagnostics, origin, command.json,
                                      surface.program, text);
    else
        command::diagnostics_print(diagnostics, origin,
                                   command.parsed.presentation, surface, text);
    tell(text);
}

void Compiler::compiled(void *context, const vroom::CompileJob &job,
                        const vroom::CompileResult &result)
{
    auto &compiler = *static_cast<Compiler *>(context);
    /* (what a program uses of somebody else's crate is said there) */
    if (!compiler.command.is_foreign || !compiler.command.makes_object())
        compiler.explain(result.diagnostics, {.directory = job.place.directory,
                                              .source = job.source.path,
                                              .words = compiler.line.words});
    for (const vroom::FileRead &file : result.dependencies.read)
        if (!rustc::is_library_file(compiler.command, file.path))
            compiler.read.push_back(compiler.storage.text_copy(file.path));
    if (compiler.command.makes_object() && result.status == Status::Ok)
        compiler.object.append_range(result.output);
    compiler.macro_answers.append_range(result.macro_answers);
}

void Compiler::linked(void *context, const vroom::LinkJob & /*job*/,
                      const vroom::LinkResult &result)
{
    static_cast<Compiler *>(context)->explain(result.diagnostics, {});
}

Status Compiler::compile(vroom::Files &files)
{
    vroom::Diagnostics diagnostics;
    const Status found = rustc::crates_find(command, files, diagnostics);
    explain(diagnostics, {});
    if (found != Status::Ok)
        return found;
    driver::standard_input_give(*command.parsed.invocation(), 0);
    /* (not .one_command: that leaves out which files were read) */
    vroom::Session session({});
    vroom::Result<vroom::PreparedCommand> prepared =
        session.prepare(std::move(*command.parsed.invocation()));
    explain(prepared.diagnostics, {});
    if (prepared.status != Status::Ok)
        return prepared.status;
    const Status status =
        session.run(prepared.value,
                    {.context = this, .compiled = compiled, .linked = linked});
    /* (the crate's words are in its storage) */
    *command.parsed.invocation() = std::move(prepared.value.invocation);
    /* (such a crate is made with the program then) */
    if (command.is_foreign && command.makes_object() &&
        status == Status::Failed)
        return Status::Ok;
    return status;
}

Status Compiler::write_file(std::string_view path, const common::Buffer &text)
{
    const int file = port::file_create(storage.text_copy(path).data());
    const bool is_written =
        file >= 0 && port::file_write_all(file, text.p, text.n);
    const int error = errno;
    if (file >= 0)
        port::file_close(file);
    if (is_written)
        return Status::Ok;
    vroom::Diagnostics diagnostics;
    const Status status =
        vroom::refuse(diagnostics, Status::SystemFailed, "output",
                      {"error writing `", path, "`: ", strerror(error)});
    explain(diagnostics, {});
    return status;
}

Status Compiler::library_write(const common::Buffer &record)
{
    const std::string_view path = command.outputs.library;
    if (object.empty() && macro_answers.empty())
        return write_file(path, record);
    common::Owned<common::vector<vroom::GivenFile>> files;
    common::Owned<common::vector<std::string_view>> members;
    files.push_back({.path = "crate", .content = {record.p, record.n}});
    if (!object.empty())
        files.push_back(
            {.path = storage.text_join({command.crate.id, ".o"}),
             .content = {static_cast<const char *>(
                             static_cast<const void *>(object.data())),
                         object.size()}});
    if (!macro_answers.empty())
        files.push_back(
            {.path = "macros",
             .content = {static_cast<const char *>(
                             static_cast<const void *>(macro_answers.data())),
                         macro_answers.size()}});
    for (const vroom::GivenFile &file : files)
        members.push_back(file.path);
    vroom::ArchiveFormat format = vroom::ArchiveFormat::Gnu;
    if (command.parsed.invocation()->toolchain.target.system ==
        vroom::System::Darwin)
        format = vroom::ArchiveFormat::Darwin;
    vroom::Session session({});
    const vroom::ArchiveResult result = session.archive(
        {.place = {.directory = line.directory, .given_files = files},
         .format = format,
         .output = path,
         .members = members});
    explain(result.diagnostics, {});
    return result.status;
}

void Compiler::announce(std::string_view path, std::string_view kind)
{
    if (path.empty() || !command.json.artifacts)
        return;
    common::Buffer text = {};
    rustc::json_artifact_print(path, kind, text);
    tell(text);
}

/* the records and the make rules, and then that each file is there */
Status Compiler::results_write(vroom::Files &files)
{
    const rustc::Outputs &outputs = command.outputs;
    rustc::variables_find(command, line.environment, read, files);
    if (read.empty())
        read.push_back(command.crate.source);
    common::Buffer record = {}, rules = {};
    command::crate_record_write(command.crate, record);
    rustc::dependencies_print(command, read, rules);
    Status status = Status::Ok;
    if (!outputs.metadata.empty())
        status = write_file(outputs.metadata, record);
    if (status == Status::Ok && !outputs.library.empty())
        status = library_write(record);
    if (status == Status::Ok && !outputs.dependencies.empty())
        status = write_file(outputs.dependencies, rules);
    common::buffer_release(&record);
    common::buffer_release(&rules);
    if (status != Status::Ok)
        return status;
    announce(outputs.metadata, "metadata");
    announce(outputs.dependencies, "dep-info");
    announce(outputs.library, "link");
    announce(outputs.program, "link");
    return status;
}

Status Compiler::run()
{
    explain(command.parsed.diagnostics, {});
    if (command.parsed.status != Status::Ok)
        return command.parsed.status;
    if (!command.questions.empty()) {
        common::Buffer text = {};
        vroom::Diagnostics diagnostics;
        const Status status = rustc::answers_print(command, diagnostics, text);
        explain(diagnostics, {});
        answer(text);
        return status;
    }
    vroom::Files files({.directory = line.directory});
    Status status = Status::Ok;
    if (command.is_compiled())
        status = compile(files);
    if (status == Status::Ok)
        status = results_write(files);
    return status;
}

int main(int count, char **arguments)
{
    /* (a deep expression nests as deep in the compiler) */
    port::stack_limit_raise(16U << 20);
    port::standard_streams_reserve();
    driver::ProcessLine process;
    driver::process_line_read(count, arguments, process);
    vroom::Files files({.directory = process.line.directory});
    vroom::Storage storage;
    vroom::Diagnostics diagnostics;
    common::Owned<common::vector<std::string_view>> words;
    const Status expanded = command::response_files_expand(
        command::Dialect::Clang, process.line.words, files, storage,
        diagnostics, words);
    command::CommandLine line = process.line;
    line.words = words;
    rustc::Command command = rustc::parse(line);
    Compiler compiler(line, command);
    if (expanded != Status::Ok) {
        compiler.say(diagnostics);
        return driver::exit_status(expanded);
    }
    Status status = compiler.run();
    if (status == Status::Ok && !compiler.all_written())
        status = Status::SystemFailed;
    return driver::exit_status(status);
}
