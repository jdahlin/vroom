/*
 * rustc-command-test.cpp: rustc's command line (src/command/rustc.cpp) as cargo
 * writes it: which files a command makes, what is compiled and what only
 * recorded, how a program finds the crates it uses, and what cargo reads.
 * Exit status 0: all hold.  The test rustc-command.
 */
#include <array>
#include <initializer_list>
#include <stdio.h>
#include <string_view>

#include "command/crate-record.h"
#include "command/rustc.h"
#include "vroom/session.h"
#include "common/vector.h"

namespace
{

namespace rustc = command::rustc;
using vroom::Status;

int failures = 0;

void check(bool holds, const char *what)
{
    if (holds)
        return;
    fprintf(stderr, "rustc-command-test: failed: %s\n", what);
    failures++;
}

using Words = std::initializer_list<std::string_view>;

constexpr auto variables = std::to_array<command::EnvironmentVariable>({
    {.name = "CARGO_PKG_VERSION", .value = "1.2.3"},
    {.name = "HOME", .value = "/home/a"},
    {.name = "SECRET", .value = "s"},
    {.name = "WANTED", .value = "w"},
});

rustc::Command parse(Words words)
{
    common::Owned<common::vector<std::string_view>> line;
    line.push_back("rustc");
    for (const std::string_view word : words)
        line.push_back(word);
    return rustc::parse({.words = line,
                         .environment = variables,
                         .directory = "/work",
                         .default_target = "x86_64-unknown-linux-gnu",
                         .resource_directory = "/vroom",
                         .now = 7});
}

std::string_view text_of(const common::Buffer &text)
{
    return {text.p, text.n};
}

bool has(const common::Buffer &text, std::string_view part)
{
    return text_of(text).find(part) != std::string_view::npos;
}

void check_outputs()
{
    const rustc::Command library =
        parse({"--crate-name", "one", "--edition=2021", "src/lib.rs",
               "--crate-type", "lib", "--emit=dep-info,metadata,link", "-C",
               "metadata=ab", "-C", "extra-filename=-cd", "--out-dir", "/o"});
    check(library.parsed.status == Status::Ok, "a library's command is read");
    check(library.outputs.library == "/o/libone-cd.rlib", "the .rlib's name");
    check(library.outputs.metadata == "/o/libone-cd.rmeta",
          "the .rmeta's name");
    check(library.outputs.dependencies == "/o/one-cd.d", "the .d's name");
    check(library.outputs.program.empty(), "a library is no program");
    check(library.is_compiled(), "one's own library is checked");
    check(library.crate.id == "one_cd" &&
              library.crate.edition == vroom::RustEdition::Rust2021,
          "what the record says of it");

    check(!parse({"--crate-name", "one", "l.rs", "--crate-type", "lib",
                  "--emit=metadata", "--cap-lints", "allow"})
               .is_compiled(),
          "a downloaded library is only recorded");
    check(parse({"--crate-name", "one", "m.rs", "--cap-lints", "allow"})
              .is_compiled(),
          "a downloaded program is compiled");

    const rustc::Command macros =
        parse({"--crate-name", "m", "l.rs", "--crate-type", "proc-macro",
               "--emit=dep-info,link", "-C", "extra-filename=-1", "--out-dir",
               "o"});
    check(macros.outputs.program == "o/libm-1.so", "a crate of macros' name");
    check(parse({"a/my-app.rs", "-o", "x"}).outputs.program == "x", "-o");
}

void check_refusals()
{
    check(parse({}).parsed.status == Status::Failed, "no source");
    check(parse({"a.rs", "--no-such"}).parsed.status == Status::Failed,
          "an option rustc has not");
    check(parse({"a.rs", "--crate-type", "dylib"}).parsed.status ==
              Status::Failed,
          "a library that is linked is refused, not left out");
    const rustc::Command both =
        parse({"a.rs", "--crate-type", "cdylib", "--crate-type", "rlib"});
    check(both.parsed.status == Status::Ok &&
              both.outputs.library == "liba.rlib",
          "... but not the rlib beside it");
    const rustc::Command checked =
        parse({"a.rs", "--crate-type", "cdylib", "--emit=metadata"});
    check(checked.parsed.status == Status::Ok &&
              checked.outputs.metadata == "liba.rmeta",
          "... nor to check it");
}

void check_answers()
{
    const rustc::Command command = parse({"-vV"});
    vroom::Diagnostics diagnostics;
    common::Buffer text = {};
    check(command.questions.size() == 1 &&
              rustc::answers_print(command, diagnostics, text) == Status::Ok,
          "-vV");
    check(has(text, "rustc 1.101.0") && has(text, "\nrelease: 1.101.0\n") &&
              has(text, "\nhost: x86_64-unknown-linux-gnu\n"),
          "what cargo reads of the version");
    text.n = 0;
    check(rustc::answers_print(
              parse({"-", "--crate-name", "___", "--print=file-names",
                     "--crate-type", "bin", "--crate-type", "rlib",
                     "--print=cfg"}),
              diagnostics, text) == Status::Ok,
          "cargo's first question");
    check(text_of(text).starts_with("___\nlib___.rlib\n") &&
              has(text, "\ntarget_arch=\"x86_64\"\n") && has(text, "\nunix\n"),
          "the names of files, and the cfgs");
    common::buffer_release(&text);
}

/* a record, and the program that uses two crates by it: `one`, and through it
   `two`, which it calls by another name */
void check_crates()
{
    vroom::Storage storage;
    constexpr auto uses = std::to_array<command::CrateUse>(
        {{.name = "other", .path = "/o/libtwo-2.rmeta"}});
    constexpr auto set = std::to_array<command::CrateVariable>(
        {{.name = "OUT_DIR", .value = "/o/out"}});
    constexpr auto conditions =
        std::to_array<std::string_view>({"feature=\"a\""});
    common::Buffer one = {}, two = {};
    command::crate_record_write({.name = "one",
                                 .id = "one-1",
                                 .source = "src/lib.rs",
                                 .directory = "/one",
                                 .edition = vroom::RustEdition::Rust2018,
                                 .conditions = conditions,
                                 .variables = set,
                                 .uses = uses},
                                one);
    command::crate_record_write({.name = "two",
                                 .id = "two-2",
                                 .source = "/two/lib.rs",
                                 .directory = "/two"},
                                two);
    command::Crate read;
    check(command::crate_record_read(text_of(one), storage, read) &&
              read.id == "one-1" && read.directory == "/one" &&
              read.edition == vroom::RustEdition::Rust2018 &&
              read.conditions.size() == 1 && read.variables.size() == 1 &&
              read.variables[0].value == "/o/out" && read.uses.size() == 1 &&
              read.uses[0].name == "other",
          "a record is read as it was written");
    check(!command::crate_record_read("!<arch>\n", storage, read),
          "rustc's .rlib is no record");
    check(!command::crate_record_read(text_of(one).substr(0, one.n / 2),
                                      storage, read),
          "half a record is none");
    /* an .rlib is an archive of the record and the crate's object */
    vroom::Session session({});
    const auto parts = std::to_array<vroom::GivenFile>(
        {{.path = "crate", .content = text_of(one)},
         {.path = "one-1.o", .content = "an object"}});
    const auto members =
        std::to_array<std::string_view>({"one-1.o", "crate"});
    const vroom::ArchiveResult archive = session.archive(
        {.place = {.directory = "/", .given_files = parts},
         .members = members});
    const std::string_view bytes(
        static_cast<const char *>(
            static_cast<const void *>(archive.output.data())),
        archive.output.size());
    command::Crate archived;
    check(archive.status == vroom::Status::Ok &&
              command::crate_record_read(bytes, storage, archived) &&
              archived.id == "one-1",
          "a record is found in an archive");

    const auto given = std::to_array<vroom::GivenFile>(
        {{.path = "/o/libone-1.rlib", .content = text_of(one)},
         {.path = "/o/libtwo-2.rmeta", .content = text_of(two)},
         {.path = "/o/libtwo-2.rlib", .content = text_of(two)},
         {.path = "/work/m.rs", .content = "fn main() {}"}});
    vroom::Files files({.directory = "/work", .given = given, .disk = false});
    rustc::Command program = parse({"m.rs", "-Zno-library", "--extern",
                                    "one=/o/libone-1.rlib"});
    vroom::Diagnostics diagnostics;
    check(rustc::crates_find(program, files, diagnostics) == Status::Ok,
          "the crates of a program are found");
    /* one of the two has no object: the other's is used all the same */
    const auto partly = std::to_array<vroom::GivenFile>(
        {{.path = "/o/libone-1.rlib", .content = bytes},
         {.path = "/o/libtwo-2.rmeta", .content = text_of(two)},
         {.path = "/o/libtwo-2.rlib", .content = text_of(two)},
         {.path = "/work/m.rs", .content = "fn main() {}"}});
    vroom::Files some({.directory = "/work", .given = partly, .disk = false});
    rustc::Command mixed =
        parse({"m.rs", "-Zno-library", "-Zlibrary-object=/o/library.o",
               "--extern", "one=/o/libone-1.rlib", "--extern",
               "two=/o/libtwo-2.rlib"});
    const Status is_found = rustc::crates_find(mixed, some, diagnostics);
    const auto &input =
        *std::get_if<vroom::SourceInput>(&mixed.parsed.invocation()->inputs[0]);
    const auto objects =
        std::get_if<vroom::RustOptions>(&input.language)->crate_objects;
    check(is_found == Status::Ok && objects.size() == 1 &&
              objects[0] == "/o/libone-1.rlib",
          "the objects that there are are used");
    rustc::Command missing = parse(
        {"m.rs", "-Zno-library", "--extern", "one=/o/libthree.rlib"});
    check(rustc::crates_find(missing, files, diagnostics) == Status::Failed,
          "a crate that is not there");
    rustc::Command bare = parse({"m.rs", "--sysroot=/none"});
    check(rustc::crates_find(bare, files, diagnostics) == Status::Failed,
          "a toolchain without the library's sources");
    common::buffer_release(&one);
    common::buffer_release(&two);
}

/* a crate's record has of the environment what cargo sets and what its sources
   name, and no more: it stays on the disk */
void check_variables()
{
    const auto given = std::to_array<vroom::GivenFile>(
        {{.path = "/work/l.rs",
          .content = "const A: &str = env!(\"WANTED\");"}});
    vroom::Files files({.directory = "/work", .given = given, .disk = false});
    rustc::Command command = parse({"l.rs", "--crate-type", "lib"});
    constexpr auto read = std::to_array<std::string_view>({"/work/l.rs"});
    rustc::variables_find(command, variables, read, files);
    bool has_package = false, has_wanted = false, has_more = false;
    for (const command::CrateVariable &v : command.crate.variables)
        if (v.name == "CARGO_PKG_VERSION")
            has_package = v.value == "1.2.3";
        else if (v.name == "WANTED")
            has_wanted = v.value == "w";
        else
            has_more = true;
    check(has_package && has_wanted, "the variables a crate can ask for");
    check(!has_more, "no others are written down");
}

} // namespace

int main()
{
    check_outputs();
    check_refusals();
    check_answers();
    check_crates();
    check_variables();
    if (!failures)
        printf("rustc-command-test: all hold\n");
    return failures != 0;
}
