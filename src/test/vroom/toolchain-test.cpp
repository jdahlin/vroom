/*
 * toolchain-test.cpp: finding a toolchain and using it (vroom/toolchain.h).
 *
 * Purpose: systems that this machine is not: each is a list of files, and its
 * answers are clang's (toolchain-systems.h).  The commands go the whole way
 * from a command line to a plan.
 *
 *   vroom-toolchain-test                      the tests; exit status 0: all hold
 *   vroom-toolchain-test --show TARGET COMMAND...
 *                                             what this machine has for it
 */
#include <stdio.h>
#include <stdlib.h>
#include <string_view>
#include <utility>

#include "command/command.h"
#include "port/clock.h"
#include "toolchain-systems.h"
#include "vroom/session.h"

namespace
{

int failures = 0;

template <class T> using List = common::Owned<common::vector<T>>;
using Prepared = vroom::Result<vroom::PreparedCommand>;

void check(bool holds, std::string_view what)
{
    if (holds)
        return;
    fprintf(stderr, "toolchain-test: failed: %.*s\n",
            static_cast<int>(what.size()), what.data());
    failures++;
}

/* ---- commands and systems, from text ---- */

void words_split(std::string_view text, List<std::string_view> &words)
{
    while (!text.empty()) {
        const size_t end = std::min(text.find(' '), text.size());
        words.push_back({text.data(), end});
        text.remove_prefix(std::min(end + 1, text.size()));
    }
}

struct Machine {
    explicit Machine(std::string_view files)
    {
        List<std::string_view> names;
        words_split(files, names);
        for (const std::string_view name : names)
            given.push_back({.path = name});
    }
    vroom::FileSource source() const
    {
        return {.directory = "/work", .given = given, .disk = false};
    }
    List<vroom::GivenFile> given;
};

Prepared prepare(vroom::Session &session, std::string_view command,
                 std::string_view target)
{
    List<std::string_view> words;
    words_split(command, words);
    words.push_back("-resource-dir=/vroom");
    command::ParsedCommand parsed = command::parse(
        command::Dialect::Clang,
        {.words = words, .directory = "/work", .default_target = target});
    if (parsed.invocation())
        return session.prepare(std::move(*parsed.invocation()));
    Prepared failed;
    for (const vroom::Diagnostic &diagnostic : parsed.diagnostics.all())
        failed.diagnostics.add(diagnostic);
    return failed;
}

/* ---- plans, as text ---- */

std::string_view kind_mark(vroom::IncludeKind kind)
{
    if (kind == vroom::IncludeKind::SystemC)
        return "C:";
    return kind == vroom::IncludeKind::SystemFramework ? "F:" : "S:";
}

std::string_view
text_of(common::VspanRange<const vroom::IncludeDirectory> directories,
        vroom::Storage &storage)
{
    std::string_view text;
    for (const vroom::IncludeDirectory &directory : directories)
        text = storage.text_join(
            {text, kind_mark(directory.kind), directory.path, " "});
    return text;
}

std::string_view text_of(const vroom::PlannedLinkInput &planned,
                         vroom::Storage &storage)
{
    const auto *input = std::get_if<vroom::LinkInput>(&planned);
    if (!input)
        return "OBJECT";
    switch (input->kind) {
    case vroom::LinkInputKind::File:
        return input->text;
    case vroom::LinkInputKind::Library:
        return storage.text_join({"-l", input->text});
    case vroom::LinkInputKind::GroupBegin:
        return "--start-group";
    case vroom::LinkInputKind::GroupEnd:
        return "--end-group";
    case vroom::LinkInputKind::AsNeededOn:
        return "--as-needed";
    case vroom::LinkInputKind::AsNeededOff:
        return "--no-as-needed";
    case vroom::LinkInputKind::PreferStatic:
        return "-Bstatic";
    case vroom::LinkInputKind::PreferShared:
        return "-Bdynamic";
    case vroom::LinkInputKind::WholeArchiveOn:
    case vroom::LinkInputKind::WholeArchiveOff:
        break;
    }
    return "?";
}

std::string_view text_of(const vroom::LinkJob &job, vroom::Storage &storage)
{
    std::string_view text;
    if (!job.options.entry.empty())
        text = storage.text_join({"--entry=", job.options.entry, " "});
    for (const vroom::PlannedLinkInput &input : job.inputs)
        text = storage.text_join({text, text_of(input, storage), " "});
    return text;
}

/* ---- the tests ---- */

void is_as_clang(std::string_view got, std::string_view expected,
                 const System &system, std::string_view command)
{
    if (got == expected)
        return;
    vroom::Storage storage;
    check(false, storage.text_join({command, " --target=", system.target,
                                    "\n  has   ", got, "\n  clang ",
                                    expected}));
}

void finds_what_clang_finds()
{
    for (const Expected &expected : expectations) {
        const System &system = *expected.system;
        const Machine machine(system.files);
        vroom::Session session({.system = machine.source()});
        const Prepared prepared =
            prepare(session, expected.command, system.target);
        if (prepared.status != vroom::Status::Ok) {
            check(false, prepared.diagnostics.all()[0].message);
            continue;
        }
        const vroom::Plan &plan = prepared.value.plan;
        vroom::Storage storage;
        const bool is_c = expected.command.contains(".c ") ||
                          expected.command.ends_with(".c");
        /* (the table has them for one C++ library; leaves_out_headers has the
           other) */
        if (&system != &debian || !expected.command.contains("-stdlib="))
            is_as_clang(text_of(plan.compiles[0].system_directories, storage),
                    is_c ? system.c_headers : system.cxx_headers, system,
                    expected.command);
        is_as_clang(text_of(*plan.link, storage), expected.link, system,
                    expected.command);
        std::string_view libraries;
        for (const std::string_view path : plan.link->system_library_directories)
            libraries = storage.text_join({libraries, path, " "});
        is_as_clang(libraries, system.libraries, system, expected.command);
        const bool is_loaded = !expected.command.contains("-static ") &&
                               !expected.command.ends_with("-static") &&
                               !expected.command.contains("-static-pie") &&
                               !expected.command.contains("-shared") &&
                               !expected.command.contains("-r");
        is_as_clang(plan.link->dynamic_linker,
                    is_loaded ? system.dynamic_linker : "", system,
                    expected.command);
        /* (what a lookup costs is mostly how often it asks) */
        const vroom::Dependencies &seen =
            prepared.value.toolchain->dependencies;
        check(seen.absent.size() + seen.present.size() + seen.listed.size() <=
                  60,
              "a lookup asks at most sixty questions");
    }
}

void leaves_out_headers()
{
    const Machine machine(debian.files);
    vroom::Session session({.system = machine.source()});
    struct Case {
        std::string_view command, first;
        uint32_t count;
    };
    static constexpr Case cases[] = {
        {.command = "clang++ -c x.cc -nostdinc", .first = {}, .count = 0},
        {.command = "clang++ -c x.cc -nostdinc++",
         .first = "/vroom/include",
         .count = 4},
        {.command = "clang++ -c x.cc -nobuiltininc -stdlib=libc++",
         .first = "/usr/include/c++/v1",
         .count = 4},
        {.command = "clang -c x.cc -stdlib=libc++",
         .first = "/usr/include/c++/v1",
         .count = 5}};
    const vroom::Toolchain *shared = nullptr;
    for (const Case &example : cases) {
        const Prepared prepared =
            prepare(session, example.command, debian.target);
        const auto &directories =
            prepared.value.plan.compiles[0].system_directories;
        check(directories.size() == example.count &&
                  (directories.empty() || directories[0].path == example.first),
              example.command);
        check(!shared || shared == prepared.value.toolchain,
              "what a source includes does not change the toolchain");
        shared = prepared.value.toolchain;
    }
    const Prepared both =
        prepare(session, "clang++ -c a.cc -x c b.c", debian.target);
    check(both.value.plan.compiles[0].system_directories.size() == 7 &&
              both.value.plan.compiles[1].system_directories.size() == 4,
          "a C file beside a C++ file gets no C++ headers");
}

/* the newest GCC has only what C needs: clang 23 takes it, and finds no
   <vector> then */
void chooses_a_gcc()
{
    const Machine machine("/usr/lib/gcc/x86_64-linux-gnu/9/crtbegin.o "
                          "/usr/lib/gcc/x86_64-linux-gnu/14/crtbegin.o "
                          "/usr/lib/gcc/x86_64-linux-gnu/15/crtbegin.o "
                          "/usr/lib/gcc/x86_64-linux-gnu/16/README "
                          "/usr/include/c++/9/vector "
                          "/usr/include/c++/14/vector "
                          "/usr/lib/x86_64-linux-gnu/crt1.o");
    vroom::Files files(machine.source());
    const vroom::Result<vroom::Toolchain> found =
        vroom::toolchain_find({.sysroot = "/"}, files);
    check(found.value.compiler_directory ==
              "/usr/lib/gcc/x86_64-linux-gnu/14",
          "the newest GCC that has C++ headers");
    uint32_t reasons = 0;
    for (const vroom::Candidate &candidate : found.value.candidates) {
        const std::string_view path = candidate.path;
        if (candidate.part != vroom::ToolchainPart::Gcc)
            continue;
        reasons +=
            (path.ends_with("/9") &&
             candidate.verdict == vroom::Verdict::Older) ||
            (path.ends_with("/15") && candidate.lacks == "include/c++") ||
            (path.ends_with("/16") && candidate.lacks == "crtbegin.o");
    }
    check(reasons == 3, "each GCC that is not used has its reason");

    vroom::Files again(machine.source());
    const vroom::Result<vroom::Toolchain> chosen = vroom::toolchain_find(
        {.gcc_directory = "/usr/lib/gcc/x86_64-linux-gnu/9/"}, again);
    check(chosen.value.compiler_directory == "/usr/lib/gcc/x86_64-linux-gnu/9",
          "or the one that was asked for");
}

/* ---- this machine ---- */

const char *verdict_name(vroom::Verdict verdict)
{
    switch (verdict) {
    case vroom::Verdict::Used:
        return "used";
    case vroom::Verdict::Older:
        return "older";
    case vroom::Verdict::Incomplete:
        return "incomplete";
    case vroom::Verdict::Absent:
        break;
    }
    return "absent";
}

int show(common::VspanRange<const std::string_view> words,
         std::string_view target)
{
    command::ParsedCommand parsed =
        command::parse(command::Dialect::Clang, {.words = words,
                                                 .directory = "/",
                                                 .default_target = target});
    vroom::Session session({});
    Prepared prepared;
    const double start = port::clock_seconds();
    if (parsed.invocation())
        prepared = session.prepare(std::move(*parsed.invocation()));
    const double used = port::clock_seconds() - start;
    for (const vroom::Diagnostics *diagnostics :
         {&parsed.diagnostics, &prepared.diagnostics})
        for (const vroom::Diagnostic &diagnostic : diagnostics->all())
            printf("%.*s\n", static_cast<int>(diagnostic.message.size()),
                   diagnostic.message.data());
    if (prepared.status != vroom::Status::Ok)
        return 1;
    vroom::Storage storage;
    const vroom::Toolchain &toolchain = *prepared.value.toolchain;
    for (const vroom::Candidate &candidate : toolchain.candidates)
        printf("%-10s %.*s %.*s\n", verdict_name(candidate.verdict),
               static_cast<int>(candidate.path.size()), candidate.path.data(),
               static_cast<int>(candidate.lacks.size()),
               candidate.lacks.data());
    std::string_view text;
    for (const vroom::CompileJob &job : prepared.value.plan.compiles)
        text = storage.text_join(
            {text, text_of(job.system_directories, storage), "\n"});
    if (prepared.value.plan.link)
        text = storage.text_join(
            {text, text_of(*prepared.value.plan.link, storage), "\n"});
    printf("%.*s", static_cast<int>(text.size()), text.data());
    const vroom::Dependencies &seen = toolchain.dependencies;
    printf("%u questions, %.0f us\n",
           seen.absent.size() + seen.present.size() + seen.listed.size(),
           used * 1e6);
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 3 && std::string_view(argv[1]) == "--show") {
        List<std::string_view> words;
        for (int i = 3; i < argc; i++)
            words.push_back(argv[i]);
        return show(words, argv[2]);
    }
    finds_what_clang_finds();
    leaves_out_headers();
    chooses_a_gcc();
    return failures != 0;
}
