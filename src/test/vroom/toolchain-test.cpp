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
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string_view>
#include <utility>

#include "command/clang.h"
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
                 std::string_view target,
                 common::VspanRange<const command::EnvironmentVariable>
                     environment = {})
{
    List<std::string_view> words;
    words_split(command, words);
    words.push_back("-resource-dir=/vroom");
    /* (a registry of its own; without one, the environment is asked) */
    static constexpr std::string_view studio = "/VS";
    vroom::WindowsPlaces places;
    if (environment.empty())
        places = {.visual_studios = {&studio, &studio + 1}, .kits = "/Kits"};
    command::ParsedCommand parsed = command::parse(
        command::Dialect::Clang,
        {.words = words, .environment = environment, .directory = "/work", .default_target = target,
         .windows = places});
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
    case vroom::LinkInputKind::Framework:
        return storage.text_join({"-framework ", input->text});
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
    case vroom::LinkInputKind::DataOn:
    case vroom::LinkInputKind::DataOff:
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
        vroom::Storage storage;
        const std::string_view command = storage.text_join(
            {expected.command, system.sysroot.empty() ? "" : " ",
             system.sysroot});
        const Prepared prepared =
            prepare(session, command, system.target);
        if (prepared.status != vroom::Status::Ok) {
            check(false, prepared.diagnostics.all()[0].message);
            continue;
        }
        const vroom::Plan &plan = prepared.value.plan;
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

/* -B: a startup file there is linked in place of the system's, the others stay */
void looks_in_prefixes_first()
{
    const Machine machine("/usr/lib/gcc/x86_64-linux-gnu/14/crtbegin.o "
                          "/usr/lib/x86_64-linux-gnu/crt1.o "
                          "/mine/crt1.o /other/crt1.o /other/crti.o");
    vroom::Files files(machine.source());
    const std::array<std::string_view, 2> prefixes = {"/mine", "/other"};
    const vroom::Result<vroom::Toolchain> found =
        vroom::toolchain_find({.prefixes = prefixes}, files);
    vroom::Storage storage;
    const vroom::Result<vroom::RuntimeInputs> runtime =
        vroom::toolchain_runtime(found.value,
                                 {.kind = vroom::LinkOutput::Executable}, {},
                                 vroom::CxxLibrary::Libstdcxx, storage);
    const auto &before = runtime.value.before;
    check(before.size() == 3 && before[0].text == "/mine/crt1.o" &&
              before[1].text == "/other/crti.o" &&
              before[2].text ==
                  "/usr/lib/gcc/x86_64-linux-gnu/14/crtbegin.o",
          "startup files come from the first prefix that has them");
}

/* what build systems read, as clang writes it */
void says_where_it_looks()
{
    const Machine machine("/usr/lib/gcc/x86_64-linux-gnu/14/crtbegin.o "
                          "/usr/lib/gcc/x86_64-linux-gnu/15/crtbegin.o "
                          "/usr/include/c++/14/vector "
                          "/usr/include/c++/15/vector "
                          "/usr/include/stdio.h /vroom/include/stddef.h "
                          "/usr/lib/x86_64-linux-gnu/crt1.o");
    vroom::Session session({.system = machine.source()});
    const Prepared prepared =
        prepare(session,
                "clang -c x.c -I here -iquote near -idirafter last "
                "-isystem before",
                "x86_64-linux-gnu");
    common::Buffer text = {};
    command::clang::include_directories_print(prepared.value.plan.compiles[0],
                                              text);
    check(std::string_view(text.p, text.n) ==
              "#include \"...\" search starts here:\n near\n"
              "#include <...> search starts here:\n here\n before\n"
              " /vroom/include\n /usr/include\n last\n"
              "End of search list.\n",
          "-v: the include directories");
    text.n = 0;
    command::clang::toolchain_print(*prepared.value.toolchain, text);
    check(std::string_view(text.p, text.n) ==
              "Found candidate GCC installation: "
              "/usr/lib/gcc/x86_64-linux-gnu/14\n"
              "Found candidate GCC installation: "
              "/usr/lib/gcc/x86_64-linux-gnu/15\n"
              "Selected GCC installation: /usr/lib/gcc/x86_64-linux-gnu/15\n",
          "-v: the GCC installations");
    text.n = 0;
    command::clang::search_directories_print(*prepared.value.toolchain,
                                             "/vroom", text);
    check(std::string_view(text.p, text.n) ==
              "programs: =\nlibraries: =/vroom:/usr/lib/gcc/x86_64-linux-gnu/15:"
              "/usr/lib/x86_64-linux-gnu:/usr/lib\n",
          "-print-search-dirs");
    common::buffer_release(&text);
}

void says_what_is_missing()
{
    const Machine machine("/usr/include/stdio.h /vroom/include/stddef.h "
                          "/usr/lib/gcc/x86_64-linux-gnu/15/crtbegin.o");
    vroom::Files files(machine.source());
    const vroom::Result<vroom::Toolchain> found =
        vroom::toolchain_find({.resource_directory = "/vroom"}, files);
    vroom::Storage storage;
    using vroom::CxxLibrary;
    check(vroom::toolchain_headers_missing(found.value, {.cxx_library = false},
                                           CxxLibrary::Libstdcxx, storage)
              .empty(),
          "C misses nothing");
    check(vroom::toolchain_headers_missing(found.value, {},
                                           CxxLibrary::Libstdcxx, storage) ==
              "no libstdc++ headers were found; looked in "
              "/usr/lib/gcc/x86_64-linux-gnu/15 (which has no include/c++)",
          "a GCC without g++");
    check(vroom::toolchain_headers_missing(found.value, {}, CxxLibrary::Libcxx,
                                           storage)
              .starts_with("no libc++ headers were found; looked in "),
          "libc++");
}

void finds_vrooms_cxx_library()
{
    const Machine machine("/usr/include/stdio.h /vroom/include/stddef.h "
                          "/vroom/cxx/vector "
                          "/usr/lib/gcc/x86_64-linux-gnu/15/crtbegin.o");
    vroom::Files files(machine.source());
    const vroom::Result<vroom::Toolchain> found = vroom::toolchain_find(
        {.resource_directory = "/vroom", .cxx_directory = "/vroom/cxx"}, files);
    vroom::Storage storage;
    check(vroom::toolchain_headers_missing(
              found.value, {}, vroom::CxxLibrary::Vroom, storage)
              .empty(),
          "vroom's own C++ library, without GCC's");
    const vroom::Result<vroom::Toolchain> none =
        vroom::toolchain_find({.cxx_directory = "/other/cxx"}, files);
    check(vroom::toolchain_headers_missing(
              none.value, {}, vroom::CxxLibrary::Vroom, storage) ==
              "vroom's own C++ library was not found; looked in /other/cxx",
          "vroom's own C++ library, which is not there");
}

void knows_c_libraries()
{
    vroom::Session session({.system = {.disk = false}});
    const Prepared musl =
        prepare(session, "clang -c x.c", "aarch64-alpine-linux-musl");
    const Prepared gnu = prepare(session, "clang -c x.c", "aarch64-linux");
    check(musl.value.toolchain->dynamic_linker == "/lib/ld-musl-aarch64.so.1" &&
              gnu.value.toolchain->dynamic_linker ==
                  "/lib/ld-linux-aarch64.so.1",
          "-musl is another system than glibc's");
    check(prepare(session, "clang -c x.c", "aarch64-linux-android").status !=
              vroom::Status::Ok,
          "one that is neither is not taken for glibc's");
}

void finds_an_sdk()
{
    static constexpr std::string_view tools =
        "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk";
    static constexpr std::string_view target = "arm64-apple-macosx14.0";
    const Machine machine(
        "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/a.h "
        "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/lib/a.tbd "
        "/other.sdk/usr/include/a.h");
    vroom::Session session({.system = machine.source()});
    const Prepared usual = prepare(session, "clang x.c", target);
    check(usual.value.toolchain->sysroot == tools &&
              usual.value.plan.link->options.sysroot == tools &&
              usual.value.plan.compiles[0].system_directories.size() == 1,
          "the command line tools' SDK");
    const command::EnvironmentVariable root = {.name = "SDKROOT",
                                               .value = "/other.sdk"};
    check(prepare(session, "clang -c x.c", target, {&root, &root + 1})
                  .value.toolchain->sysroot == "/other.sdk",
          "SDKROOT's");
    const command::EnvironmentVariable gone = {.name = "SDKROOT",
                                               .value = "/no.sdk"};
    check(prepare(session, "clang -c x.c", target, {&gone, &gone + 1})
                  .value.toolchain->sysroot == tools,
          "a SDKROOT that is not there is no SDK");
    vroom::Session empty({.system = {.disk = false}});
    const Prepared none = prepare(empty, "clang x.c", target);
    check(none.status == vroom::Status::Failed &&
              none.diagnostics.all()[0].message.starts_with(
                  "no macOS SDK was found; looked in /Library/"),
          "none at all is said by the link");
}

/* the newest that is whole, of what the registry does not know */
void finds_visual_studio()
{
    static constexpr std::string_view target = "x86_64-pc-windows-msvc";
#define STUDIO "C:/Program Files/Microsoft Visual Studio/"
#define KITS "C:/Program Files/Windows Kits/10/"
    static constexpr auto installed = std::to_array<vroom::GivenFile>({
        {.path = STUDIO "2022/Community/VC/Tools/MSVC/14.9.1/include/"
                        "vcruntime.h"},
        {.path = STUDIO "2022/BuildTools/VC/Tools/MSVC/14.44.3/include/"
                        "vcruntime.h"},
        {.path = STUDIO "18/Community/VC/Tools/MSVC/14.50.1/bin/cl.exe"},
        {.path = STUDIO "Installer/setup.exe"},
        {.path = KITS "Include/10.0.26100.0/ucrt/stdio.h"},
        {.path = KITS "Include/10.0.9.0/ucrt/stdio.h"},
        {.path = KITS "Include/10.0.9.0/shared/winerror.h"},
        {.path = KITS "Include/10.0.9.0/um/windows.h"},
        {.path = KITS "Lib/10.0.9.0/ucrt/x64/ucrt.lib"},
        {.path = KITS "Lib/10.0.9.0/um/x64/kernel32.lib"}});
#undef STUDIO
#undef KITS
    vroom::Session session(
        {.system = {.directory = "/work", .given = installed, .disk = false}});
    static constexpr auto programs = std::to_array<command::EnvironmentVariable>({
        {.name = "ProgramFiles", .value = R"(C:\Program Files\)"}});
    const Prepared found = prepare(session, "clang x.c", target, programs);
    check(found.status == vroom::Status::Ok, "a link has all it needs");
    const vroom::Toolchain &toolchain = *found.value.toolchain;
    check(toolchain.headers.size() == 4 &&
              toolchain.headers[0].directory.path.contains("/14.44.3/") &&
              toolchain.headers[1].directory.path.contains("/10.0.9.0/"),
          "the newest tools and SDK that are whole");
    uint32_t reasons = 0;
    for (const vroom::Candidate &candidate : toolchain.candidates)
        reasons += candidate.lacks == "include/vcruntime.h" ||
                   candidate.lacks == "shared/winerror.h";
    check(reasons == 2, "what the newer ones lack");

    static constexpr auto prompt = std::to_array<command::EnvironmentVariable>({
        {.name = "INCLUDE", .value = R"(C:\vc\include;C:\sdk\ucrt\;)"},
        {.name = "LIB", .value = R"(C:\vc\lib)"}});
    const Machine machine("C:/vc/include/a.h C:/sdk/ucrt/a.h C:/vc/lib/a.lib");
    vroom::Session developer({.system = machine.source()});
    const Prepared said = prepare(developer, "clang x.c", target, prompt);
    check(said.status == vroom::Status::Ok &&
              said.value.toolchain->headers.size() == 2 &&
              said.value.toolchain->headers[1].directory.path ==
                  "C:/sdk/ucrt" &&
              said.value.toolchain->library_directories.size() == 1,
          "INCLUDE and LIB are used as they are");
}

void finds_older_wasm_sysroots()
{
    const Machine wasi("/sdk/include/wasm32-wasi/stdio.h "
                       "/sdk/lib/wasm32-wasi/crt1.o");
    vroom::Session session({.system = wasi.source()});
    const Prepared old =
        prepare(session, "clang x.c --sysroot=/sdk", "wasm32-wasip1");
    check(old.status == vroom::Status::Ok &&
              old.value.toolchain->startup_directory ==
                  "/sdk/lib/wasm32-wasi" &&
              old.value.toolchain->command_start.empty(),
          "a WASI SDK of before the version numbers");
    const Machine emscripten("/include/compat/a.h /include/stdio.h");
    vroom::Session other({.system = emscripten.source()});
    const Prepared compat =
        prepare(other, "clang -c x.c", "wasm32-unknown-emscripten");
    check(compat.value.toolchain->headers.size() == 2 &&
              compat.value.toolchain->headers[0].directory.path ==
                  "/include/compat",
          "Emscripten's own headers are first");
}

void replaces_libgcc()
{
    const Machine machine(
        "/m/x86_64-w64-mingw32/lib/crt2.o /m/x86_64-w64-mingw32/lib/crtbegin.o "
        "/m/include/c++/v1/vector "
        "/vroom/lib/x86_64-w64-windows-gnu/libvccrt.a");
    vroom::Session session({.system = machine.source()});
    const Prepared prepared = prepare(
        session, "clang++ x.cc --sysroot=/m -stdlib=libc++ -mwindows -static",
        "x86_64-w64-mingw32");
    vroom::Storage storage;
    check(prepared.status == vroom::Status::Ok &&
              text_of(*prepared.value.plan.link, storage)
                  .ends_with("OBJECT -lc++ --start-group -lmingw32 "
                             "/vroom/lib/x86_64-w64-windows-gnu/libvccrt.a "
                             "-lunwind -lmoldname -lmingwex -lmsvcrt -lgdi32 "
                             "-lcomdlg32 -ladvapi32 -lshell32 -luser32 "
                             "-lkernel32 --end-group "
                             "/m/x86_64-w64-mingw32/lib/crtend.o "),
          "a MinGW without libgcc gets vroom's runtime library");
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
    vroom::Storage storage;
    command::ParsedCommand parsed =
        command::parse(command::Dialect::Clang, {.words = words,
                                                 .directory = "/",
                                                 .default_target = target, .windows = vroom::windows_places_find(storage)});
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
    looks_in_prefixes_first();
    says_where_it_looks();
    says_what_is_missing();
    finds_vrooms_cxx_library();
    knows_c_libraries();
    finds_an_sdk();
    finds_visual_studio();
    finds_older_wasm_sysroots();
    replaces_libgcc();
    return failures != 0;
}
