/*
 * rustc-answers.cpp: what a rustc command answers in place of a compile, and
 * what cargo reads of a compile besides its messages (command/rustc.h).
 */
#include <array>

#include "command/rustc.h"
#include "common/json.h"
#include "help-table.h"
#include "command/make-quote.h"
#include "rustc-options.h"
#include "text.h"
#include "vroom/rust-conditions.h"

namespace command::rustc
{

using vroom::Status;

static void write(common::Buffer &text,
                  std::initializer_list<std::string_view> parts)
{
    for (const std::string_view part : parts)
        common::buffer_append(&text, part.data(), part.size());
}

/* ---- the answers ---- */

static void help_print(common::Buffer &text)
{
    write(text, {"Usage: vrustc [OPTIONS] INPUT\n\nOptions:\n"});
    help_table_print(options, text);
    help_table_print(codegen_options, text);
    help_table_print(unstable_options, text);
}

static void version_print(const Command &command, bool is_verbose,
                          common::Buffer &text)
{
    write(text, {"rustc ", version_number, " (vroom)\n"});
    /* (cargo and the crates that ask for a version read these lines; the
       commit is what a build of rustc that knows none says) */
    if (is_verbose)
        write(text, {"binary: rustc\ncommit-hash: unknown\n"
                     "commit-date: unknown\nhost: ",
                     command.host, "\nrelease: ", version_number, "\n"});
}

/* rustc's names, whatever the command would write */
static void file_names_print(const Command &command, common::Buffer &text)
{
    const bool is_windows =
        command.parsed.invocation()->toolchain.target.system ==
        vroom::System::Windows;
    const bool is_darwin =
        command.parsed.invocation()->toolchain.target.system ==
        vroom::System::Darwin;
    std::string_view program = "", before = "lib", dynamic = ".so",
                     archive = ".a";
    if (is_darwin)
        dynamic = ".dylib";
    if (is_windows) {
        program = ".exe";
        before = "";
        dynamic = ".dll";
        archive = ".lib";
    }
    const std::string_view name = command.crate.name;
    for (const CrateType type : command.types)
        switch (type) {
        case CrateType::Program:
            write(text, {name, program, "\n"});
            break;
        case CrateType::Library:
            write(text, {"lib", name, ".rlib\n"});
            break;
        case CrateType::ProceduralMacros:
        case CrateType::DynamicLibrary:
            write(text, {before, name, dynamic, "\n"});
            break;
        case CrateType::StaticLibrary:
            write(text, {before, name, archive, "\n"});
            break;
        }
    if (command.types.empty())
        write(text, {name, program, "\n"});
}

Status answers_print(const Command &command, vroom::Diagnostics &diagnostics,
                     common::Buffer &text)
{
    const vroom::Invocation &invocation = *command.parsed.invocation();
    const auto &rust = *std::get_if<vroom::RustOptions>(
        &std::get_if<vroom::SourceInput>(&invocation.inputs[0])->language);
    Status status = Status::Ok;
    for (const Question question : command.questions) {
        switch (question) {
        case Question::Help:
            help_print(text);
            break;
        case Question::Version:
        case Question::VerboseVersion:
            version_print(command, question == Question::VerboseVersion, text);
            break;
        case Question::FileNames:
            file_names_print(command, text);
            break;
        case Question::CrateName:
            write(text, {command.crate.name, "\n"});
            break;
        case Question::Sysroot:
            write(text, {rust.sysroot, "\n"});
            break;
        case Question::TargetLibraries:
            write(text, {rust.sysroot, "/lib/rustlib/",
                         invocation.toolchain.target.triple, "/lib\n"});
            break;
        case Question::HostTriple:
            write(text, {command.host, "\n"});
            break;
        case Question::Targets:
            write(text, {"aarch64-apple-darwin\naarch64-unknown-linux-gnu\n"
                         "x86_64-pc-windows-msvc\nx86_64-unknown-linux-gnu\n"});
            break;
        case Question::Conditions:
            status = vroom::rust_conditions_print(rust, invocation.codegen,
                                                  invocation.toolchain.target,
                                                  diagnostics, text);
            for (const std::string_view condition : rust.conditions)
                write(text, {condition, "\n"});
            break;
        case Question::SplitDebugInformation:
            write(text, {"off\n"});
            break;
        case Question::NativeLibraries:
            break;
        }
        if (status != Status::Ok)
            return status;
    }
    return status;
}

/* ---- the files and variables that a compile depends on ---- */

bool is_library_file(const Command &command, std::string_view path)
{
    const LibraryPlaces &library = command.library;
    return (!library.sysroot.empty() && path.starts_with(library.sysroot)) ||
           path == library.image || path == library.object ||
           path.starts_with('<');
}

void dependencies_print(const Command &command,
                        common::VspanRange<const std::string_view> read,
                        common::Buffer &text)
{
    vroom::Storage storage;
    for (const std::string_view target :
         {command.outputs.program, command.outputs.library,
          command.outputs.metadata, command.outputs.dependencies}) {
        if (target.empty())
            continue;
        write(text, {make_quote(storage, target), ":"});
        for (const std::string_view path : read)
            write(text, {" ", make_quote(storage, path)});
        write(text, {"\n\n"});
    }
    for (const std::string_view path : read)
        write(text, {make_quote(storage, path), ":\n"});
    /* (cargo leaves out those that it sets itself) */
    for (const CrateVariable &variable : command.crate.variables) {
        write(text, {"\n# env-dep:", variable.name, "="});
        for (const char &c : variable.value) {
            if (c == '\n')
                write(text, {"\\n"});
            else if (c == '\r')
                write(text, {"\\r"});
            else if (c == '\\')
                write(text, {"\\\\"});
            else
                write(text, {{&c, 1}});
        }
    }
    write(text, {"\n"});
}

} // namespace command::rustc
