/*
 * compile-test.cpp: Session::compile.
 *
 * Purpose: each language, target and level compiles, and a session that has
 * compiled much else gives the bytes that a new one gives: object, assembly,
 * preprocessed text, macros and depfile.  And what no command line shows: messages as records, outputs that appear together,
 * dependencies with digests, given sources, and many compiles at a time.
 * Boundary: whether the code is right is the other suites' to say.
 *
 *   vroom-compile-test SOURCES OUTPUTS    exit status 0: all hold
 *   vroom-compile-test --command OUTPUTS WORDS...
 *       one command, with this machine's toolchain; "@FILE" is /FILE, and its
 *       output is made.o
 */
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>

#include "command/command.h"
#include "common/digest.h"
#include "frontend/pp/pp.h"
#include "port/file.h"
#include "port/path.h"
#include "vroom/executor.h"
#include "vroom/kept.h"
#include "vroom/session.h"

namespace
{

int failures = 0;

void check(bool holds, std::string_view what, std::string_view more = {})
{
    if (holds)
        return;
    fprintf(stderr, "compile-test: failed: %.*s%s%.*s\n",
            static_cast<int>(what.size()), what.data(), more.empty() ? "" : ": ", static_cast<int>(more.size()), more.empty() ? "" : more.data());
    failures++;
}

template <class T> using List = common::Owned<common::vector<T>>;

const char *sources = nullptr;
const char *outputs = nullptr;
constexpr int64_t build_time = 1700000000;

/* ---- files ---- */

const char *output_path(std::string_view name, vroom::Storage &storage)
{
    return storage.text_join({outputs, "/", name}).data();
}

void output_remove(std::string_view name)
{
    vroom::Storage storage;
    port::path_remove(output_path(name, storage));
}

bool output_exists(std::string_view name)
{
    vroom::Storage storage;
    return !port::path_access(output_path(name, storage), port::ACCESS_EXISTS);
}

/* the file's bytes; empty as well when there is none */
void output_read(std::string_view name, List<char> &to)
{
    vroom::Storage storage;
    port::MappedFile mapping;
    port::FileStat information{};
    to.clear();
    if (!port::file_map(output_path(name, storage), &mapping, &information))
        return;
    const void *bytes = mapping.p;
    to.append_range(
        std::string_view(static_cast<const char *>(bytes), mapping.n));
}

std::string_view text_of(const List<char> &bytes)
{
    return {bytes.data(), bytes.size()};
}

std::string_view text_of(const List<uint8_t> &bytes)
{
    const void *text = bytes.data();
    return {static_cast<const char *>(text), bytes.size()};
}

/* ---- the two sides ---- */

/* a command's words, "@" standing for the sources' directory */
void words_split(std::string_view line, vroom::Storage &storage,
                 List<std::string_view> &words)
{
    while (!line.empty()) {
        size_t end = line.find(' ');
        if (end == line.npos)
            end = line.size();
        std::string_view word = line;
        word.remove_suffix(line.size() - end);
        if (word.starts_with('@')) {
            word.remove_prefix(1);
            word = storage.text_join({sources, "/", word});
        }
        if (!word.empty())
            words.push_back(storage.text_copy(word));
        line.remove_prefix(end == line.size() ? end : end + 1);
    }
}

/* what one side made of a command */
struct Made {
    bool succeeded = false;
    List<char> output; /* a.out here, or what went to the output stream */
    List<char> depfile;
};

void files_take(Made &made)
{
    if (made.output.empty())
        output_read("made.o", made.output);
    output_read("made.d", made.depfile);
    output_remove("made.o");
    output_remove("made.d");
}

/* where this build has the compiler's own headers, without "include" */
std::string_view resource_directory()
{
#ifdef VCC_RESDIR
    std::string_view directory = VCC_RESDIR;
    static constexpr std::string_view last = "/include";
    if (directory.ends_with(last))
        directory.remove_suffix(last.size());
    return directory;
#else /* (a host whose build has none: what is compared reads no such header) */
    return "/vroom";
#endif
}

/* a command as the library has it; nothing is looked for on this machine */
class Prepared
{
  public:
    explicit Prepared(vroom::Session &session, std::string_view line)
    {
        List<std::string_view> words;
        words_split(line, storage, words);
        parsed = command::parse(command::Dialect::Clang,
                                {.words = words,
                                 .directory = outputs,
                                 .default_target = "x86_64-unknown-linux-gnu",
                                 .resource_directory = resource_directory(),
                                 .now = build_time});
        for (const vroom::Diagnostic &one : parsed.diagnostics.all())
            if (one.severity >= vroom::Severity::Error)
                check(false, line, one.message);
        vroom::Invocation *invocation = parsed.invocation();
        if (!invocation)
            return;
        command = session.prepare(std::move(*invocation));
        for (const vroom::Diagnostic &one : command.diagnostics.all())
            if (one.severity >= vroom::Severity::Error)
                check(false, line, one.message);
        if (command.status == vroom::Status::Ok &&
            command.value.plan.compiles.size() == 1)
            job = command.value.plan.compiles[0];
    }
    const vroom::PreparedCommand &whole() const
    {
        return command.value;
    }
    vroom::CompileJob job;

  private:
    vroom::Storage storage;
    command::ParsedCommand parsed;
    vroom::Result<vroom::PreparedCommand> command;
};

vroom::SessionOptions no_machine()
{
    return {.system = {.disk = false}};
}

void new_run(vroom::Session &session, std::string_view line, Made &made,
             List<char> &messages)
{
    const Prepared prepared(session, line);
    const vroom::CompileResult result = session.compile(prepared.job);
    made.succeeded = result.status == vroom::Status::Ok;
    made.output.append_range(text_of(result.output));
    for (const vroom::Diagnostic &one : result.diagnostics.all()) {
        messages.append_range(one.message);
        messages.push_back('\n');
    }
    files_take(made);
}

void file_make(const char *name, std::string_view text)
{
    vroom::Storage storage;
    const int file = port::file_create(output_path(name, storage), 0666);
    check(file >= 0 && port::file_write_all(file, text.data(), text.size()),
          "a source is written");
    if (file >= 0)
        port::file_close(file);
}

/* ---- the same bytes ---- */

/* what differed is kept beside the outputs: differs-N.before and .after */
void difference_keep(std::string_view before, std::string_view after)
{
    static int number = 0;
    std::array<char, 40> name{};
    vroom::Storage storage;
    number++;
    for (const std::string_view side : {before, after}) {
        snprintf(name.data(), name.size(), "differs-%d.%s", number,
                 side.data() == before.data() ? "before" : "after");
        const int file =
            port::file_create(output_path(name.data(), storage), 0666);
        if (file < 0)
            continue;
        check(port::file_write_all(file, side.data(), side.size()),
              "a difference is kept");
        port::file_close(file);
    }
    fprintf(stderr, "  differs-%d\n", number);
}

void difference_show(std::string_view line, std::string_view what,
                     std::string_view before, std::string_view after)
{
    size_t at = 0;
    while (at < before.size() && at < after.size() && before[at] == after[at])
        at++;
    size_t begin = at;
    while (begin && before[begin - 1] != '\n' && at - begin < 100)
        begin--;
    fprintf(stderr, "%.*s: %.*s: %zu and %zu bytes, differ at %zu\n",
            static_cast<int>(line.size()), line.data(),
            static_cast<int>(what.size()), what.data(), before.size(),
            after.size(), at);
    difference_keep(before, after);
    for (std::string_view side : {before, after}) {
        side.remove_prefix(begin < side.size() ? begin : side.size());
        if (side.size() > 160)
            side.remove_suffix(side.size() - 160);
        bool is_text = true;
        for (const char c : side)
            is_text = is_text && (c >= ' ' || c == '\n' || c == '\t');
        if (is_text)
            fprintf(stderr, "  | %.*s\n", static_cast<int>(side.size()),
                    side.data());
    }
    failures++;
}

void same(vroom::Session &session, std::string_view line)
{
    Made before, after;
    List<char> messages;
    vroom::Session fresh(no_machine());
    new_run(fresh, line, before, messages);
    new_run(session, line, after, messages);
    if (!before.succeeded || !after.succeeded) {
        check(before.succeeded, "a new session compiles", line);
        check(after.succeeded, "a used session compiles", line);
        fprintf(stderr, "%.*s", static_cast<int>(messages.size()),
                messages.data());
        return;
    }
    check(!before.output.empty() || line.contains("-fsyntax-only"),
          "there is an output", line);
    if (text_of(before.output) != text_of(after.output))
        difference_show(line, "output", text_of(before.output),
                        text_of(after.output));
    if (text_of(before.depfile) != text_of(after.depfile))
        difference_show(line, "depfile", text_of(before.depfile),
                        text_of(after.depfile));
}

struct Compared {
    std::string_view options;
    bool cxx_code = true; /* false: C++ is only analysed for it */
};
constexpr auto targets = std::to_array<Compared>({
    {.options = "--target=x86_64-linux-gnu"},
    {.options = "--target=x86_64-linux-musl"},
    {.options = "--target=aarch64-linux-gnu"},
    {.options = "--target=aarch64-linux-musl"},
    {.options = "--target=aarch64-pc-windows-msvc"},
    {.options = "--target=arm64-apple-darwin"},
    {.options = "--target=x86_64-pc-windows-msvc"},
    {.options = "--target=x86_64-w64-mingw32",
     .cxx_code = false},
    {.options = "--target=wasm32-unknown-emscripten"},
    {.options = "--target=wasm64-unknown-emscripten"},
    {.options = "--target=wasm32-unknown-wasi"},
});

void same_everywhere(vroom::Session &session, std::string_view options,
                     bool is_code)
{
    for (const Compared &target : targets) {
        vroom::Storage storage;
        same(session, storage.text_join({"clang @unit.c ", target.options,
                                         " -nostdinc ", options}));
        if (!is_code || target.cxx_code)
            same(session, storage.text_join({"clang++ @unit.cpp ",
                                             target.options, " -nostdinc ",
                                             options}));
    }
}

void same_bytes()
{
    vroom::Session session(no_machine());
    same_everywhere(session, "-E -dM", false);
    same_everywhere(session, "-E -dM -O2 -fPIC", false);
    same_everywhere(session, "-E", false);
    for (const std::string_view level : {"-O0", "-O1", "-O2", "-O3", "-Os"}) {
        vroom::Storage storage;
        same_everywhere(session, storage.text_join({level, " -c -o made.o"}), true);
    }
    same_everywhere(session, "-O2 -S -o -", true);
    same_everywhere(session, "-O1 -g -c -o made.o -MD -MF made.d -MT made.o", true);
    same_everywhere(session, "-fsyntax-only", false);
    same_everywhere(session, "-M -MT made.o", false);

    for (const std::string_view options :
         {"clang @unit.c -E -P", "clang @unit.c -E -dD", "clang @unit.c -E -C",
          "clang @unit.c -E -undef", "clang -ffreestanding @unit.c -E -dM", "clang++ -ffreestanding @unit.cpp -E -dM", "clang -fpic @unit.c -E -dM", "clang -fpie @unit.c -E -dM", "clang -pthread @unit.c -E", "clang -std=c89 @unit.c -E -dM",
          "clang -std=gnu89 @unit.c -E -dM", "clang -std=c99 @unit.c -E -dM",
          "clang -std=c23 @unit.c -E -dM", "clang -std=c2y @unit.c -E -dM",
          "clang -march=haswell @unit.c -E -dM",
          "clang -mavx2 -mno-sse4.2 @unit.c -E -dM",
          "clang -ffast-math -O2 @unit.c -E -dM",
          "clang -fshort-wchar -funsigned-char @unit.c -E -dM",
          "clang -DEXTRA=4 -UEXTRA -DEXTRA=5 @unit.c -c -o made.o",
          "clang -include @part.h @unit.c -E",
          "clang -imacros @part.h @unit.c -E",
          "clang -O2 -march=x86-64-v3 -ffast-math @unit.c -c -o made.o",
          "clang -O2 -mno-red-zone -fno-jump-tables @unit.c -c -o made.o",
          "clang -O2 -fstack-protector-strong @unit.c -c -o made.o",
          "clang -O2 -ffunction-sections -fdata-sections @unit.c -c -o made.o",
          "clang -O2 -fno-omit-frame-pointer -fwrapv @unit.c -c -o made.o",
          "clang -O2 -fno-pic -fno-pie @unit.c -c -o made.o",
          "clang -O2 -fPIC -fvisibility=hidden @unit.c -c -o made.o",
          "clang -O2 -fcf-protection=full @unit.c -c -o made.o",
          "clang -O2 -fno-asynchronous-unwind-tables @unit.c -c -o made.o",
          "clang -O2 -fno-vectorize -fno-inline @unit.c -c -o made.o",
          "clang -O2 -g -gdwarf-4 @unit.c -c -o made.o",
          "clang++ -std=c++17 @unit.cpp -E -dM",
          "clang++ -std=c++26 @unit.cpp -E -dM",
          "clang++ -std=c++14 -faligned-allocation @unit.cpp -E -dM",
          "clang++ -fno-sized-deallocation -Wno-deprecated @unit.cpp -E -dM",
          "clang++ -x objective-c++ @unit.cpp -E -dM",
          "clang++ -std=gnu++23 -fno-exceptions -fno-rtti @unit.cpp -E -dM",
          "clang++ -O2 -fno-exceptions -fno-rtti @unit.cpp -c -o made.o",
          "clang++ -O2 -fvisibility-inlines-hidden @unit.cpp -c -o made.o",
          "clang++ -std=c++23 -DEXTRA=9 @unit.cpp -S -o -",
          "clang --target=x86_64-linux-gnu @x64.S -E",
          "clang --target=x86_64-linux-gnu @x64.S -c -o made.o -MD -MF made.d",
          "clang --target=x86_64-linux-gnu -g @x64.S -c -o made.o",
          "clang --target=aarch64-linux-gnu @a64.s -c -o made.o",
          "clang --edition 2021 @unit.rs -c -o made.o",
          "clang -O2 @unit.rs -c -o made.o",
          "clang -O2 @unit.rs -S -o -"}) {
        vroom::Storage storage;
        std::string_view line = options;
        if (!line.contains("--target="))
            line = storage.text_join({line, " --target=x86_64-linux-gnu"});
        same(session, line);
    }
}

/* ---- what no command line shows ---- */

const vroom::Diagnostic *message_find(const vroom::CompileResult &result,
                                      std::string_view part)
{
    for (const vroom::Diagnostic &one : result.diagnostics.all())
        if (one.message.contains(part))
            return &one;
    return nullptr;
}

void messages_are_records()
{
    vroom::Session session(no_machine());
    output_remove("made.o");
    const Prepared prepared(
        session, "clang -Wall @wrong.c -c -o made.o -MD -MF made.d");
    const vroom::CompileResult result = session.compile(prepared.job);
    check(result.status == vroom::Status::Failed, "a wrong source has failed");
    check(!output_exists("made.o") && !output_exists("made.d") &&
              result.output.empty(),
          "what failed leaves no file");
    const vroom::Diagnostic *in_header = message_find(result, "'absent'");
    const vroom::Diagnostic *in_source = message_find(result, "'missing'");
    check(in_header && in_source, "both errors are there");
    if (!in_header || !in_source)
        return;
    check(in_source->severity == vroom::Severity::Error &&
              in_source->location.path.ends_with("wrong.c") &&
              in_source->location.line == 5 &&
              in_source->location.column == 12 &&
              in_source->source_line == "    return missing;" &&
              in_source->included_from.empty(),
          "an error has its place and its line");
    check(in_header->location.path.ends_with("wrong.h") &&
              in_header->included_from.size() == 1 &&
              in_header->included_from[0].path.ends_with("wrong.c") &&
              in_header->included_from[0].line == 2,
          "one in a header has its #include");
    const vroom::Diagnostic *syntax = message_find(result, "expected ';'");
    check(syntax && syntax->fixes.size() == 1 &&
              syntax->fixes[0].replacement == ";",
          "a missing ';' comes with its repair");
    check(result.dependencies.read.size() == 2,
          "a failed compile has its dependencies");
}

/* `job` with `text` as the source `path` */
vroom::CompileResult given_compile(vroom::Session &session, const char *line,
                                   std::string_view path,
                                   std::string_view text)
{
    Prepared prepared(session, line);
    const vroom::GivenFile file = {.path = path, .content = text};
    prepared.job.source.path = path;
    prepared.job.place.given_files = {&file, &file + 1};
    return session.compile(prepared.job);
}

bool is_at(const vroom::Diagnostic &one, vroom::Severity severity,
           uint32_t line, std::string_view text)
{
    return one.severity == severity && one.location.path == "given" &&
           one.location.line == line && one.message == text;
}

/* what the layers without an engine say: as records too, one for each */
void messages_of_every_layer()
{
    vroom::Session session(no_machine());
    const vroom::CompileResult assembled =
        given_compile(session,
                      "clang --target=x86_64-linux-gnu -x assembler -c given "
                      "-o -",
                      "given",
                      ".macro twice\n bogus\n.endm\n"
                      "  absent r1\n.warning \"careful\"\n twice\n");
    const auto errors = assembled.diagnostics.all();
    check(assembled.status == vroom::Status::Failed && errors.size() == 3,
          "each message of the assembler is one");
    if (errors.size() == 3) {
        check(is_at(errors[0], vroom::Severity::Error, 4,
                    "invalid instruction mnemonic 'absent'") &&
                  errors[0].source_line->contains("absent r1"),
              "an error of the assembler has its place and its statement");
        check(is_at(errors[1], vroom::Severity::Warning, 5, "careful"),
              ".warning is a warning, in its place among the errors");
        check(errors[2].notes.size() == 1 &&
                  is_at(errors[2].notes[0], vroom::Severity::Note, 6,
                        "while in macro instantiation"),
              "an error in a macro says where that is called");
    }
    const vroom::CompileResult rust = given_compile(
        session, "clang --target=x86_64-linux-gnu -x rust -c given -o -",
        "given", "fn main() {\n    let x: u32 = \"a\";\n}\n");
    const auto mismatch = rust.diagnostics.all();
    check(rust.status == vroom::Status::Failed && mismatch.size() == 1 &&
              mismatch[0].id == "E0308" && mismatch[0].location.line == 2 &&
              mismatch[0].location.column == 18 &&
              mismatch[0].source_line == "    let x: u32 = \"a\";",
          "an error of Rust's front end has its code, place and line");

    /* a layer that gives up */
    file_make("walked.c", "int walked(int x) { return x + 1; }\n");
    Prepared prepared(session, "clang -c walked.c -o made.o");
    prepared.job.inspection.failing_function = "walked";
    const vroom::CompileResult ended = session.compile(prepared.job);
    const auto words = ended.diagnostics.all();
    check(ended.status == vroom::Status::SystemFailed && words.size() == 1 &&
              words[0].severity == vroom::Severity::Error &&
              words[0].message == "out of memory",
          "a layer that gives up is heard");
}

/* clang's -verify: the source says what is to be said of it */
void expected_messages()
{
    vroom::Session session(no_machine());
    constexpr const char *command =
        "clang -std=c++20 -x c++ -Xclang -verify -c given -o -";
    const vroom::CompileResult right = given_compile(
        session, command, "given",
        "int f() { return x; } // expected-error {{undeclared identifier}}\n");
    check(right.status == vroom::Status::Ok &&
              right.diagnostics.all().empty() && right.output.empty(),
          "the errors that a source expects are none, and nothing is made");
    const vroom::CompileResult wrong = given_compile(
        session, command, "given",
        "int f() { return x; } // expected-error {{something else}}\n");
    const auto errors = wrong.diagnostics.all();
    check(wrong.status == vroom::Status::Failed && errors.size() == 2 &&
              errors[0].message.contains("expected but not seen") &&
              errors[0].notes.size() == 1 &&
              errors[1].message.contains("seen but not expected") &&
              errors[1].notes.size() == 1,
          "what is missing and what is too much are an error each");
    const vroom::CompileResult fatal = given_compile(
        session, "clang -x c -Xclang -verify -c given -o -", "given",
        "#include \"absent.h\" // expected-error {{file not found}}\n");
    check(fatal.status == vroom::Status::Ok,
          "an error that ends the unit is compared too");
}

void groups_and_promotion()
{
    vroom::Session session(no_machine());
    static constexpr std::string_view text =
        "int f(void) { int unused; return 0; }\n";
    const vroom::CompileResult warned = given_compile(
        session, "clang -Wall -fsyntax-only given.c", "given.c", text);
    const vroom::CompileResult raised = given_compile(
        session, "clang -Wall -Werror -fsyntax-only given.c", "given.c", text);
    const vroom::Diagnostic *warning = message_find(warned, "unused variable");
    const vroom::Diagnostic *error = message_find(raised, "unused variable");
    check(warned.status == vroom::Status::Ok && warning &&
              warning->severity == vroom::Severity::Warning &&
              warning->group == "unused-variable" && !warning->raised_to_error,
          "a warning has its group");
    check(raised.status == vroom::Status::Failed && error &&
              error->severity == vroom::Severity::Error &&
              error->raised_to_error,
          "-Werror makes it an error, and says so");

    static constexpr std::string_view extension =
        "int f(int n) { int v[n]; return sizeof v; }\n";
    const vroom::CompileResult pedantic = given_compile(
        session, "clang++ -std=c++20 -pedantic-errors -fsyntax-only given.cc",
        "given.cc", extension);
    const vroom::CompileResult group = given_compile(
        session, "clang++ -std=c++20 -Werror=pedantic -fsyntax-only given.cc",
        "given.cc", extension);
    const vroom::CompileResult last = given_compile(
        session, "clang++ -std=c++20 -Werror -Wno-error -fsyntax-only given.cc",
        "given.cc", extension);
    check(pedantic.status == vroom::Status::Failed &&
              group.status == vroom::Status::Ok &&
              last.status == vroom::Status::Ok,
          "-pedantic-errors is more than -Werror=pedantic; the last of "
          "-Werror and -Wno-error counts");
}

/* -fcf-protection: __CET__, and what the object's note says it is ready for */
void branch_protection()
{
    struct Row {
        const char *command;
        std::string_view macro, note; /* empty: none */
    };
    static constexpr std::array rows = {
        Row{"clang -S -o - -fcf-protection=branch a.c", "cet_1",
            "3221225474\n\t.long\t4\n\t.long\t1\n"},
        Row{"clang -S -o - -fcf-protection=return a.c", "cet_2",
            "3221225474\n\t.long\t4\n\t.long\t2\n"},
        Row{"clang++ -S -o - -fcf-protection=full a.c", "cet_3",
            "3221225474\n\t.long\t4\n\t.long\t3\n"},
        Row{"clang -S -o - -fcf-protection=none a.c", "", ""}};
    vroom::Session session(no_machine());
    for (const Row &row : rows) {
        const vroom::CompileResult made =
            given_compile(session, row.command, "a.c",
                          "#define NAME_(N) cet_##N\n"
                          "#define NAME(N) NAME_(N)\n"
                          "#ifdef __CET__\n"
                          "int NAME(__CET__) = 1;\n"
                          "#endif\n");
        const std::string_view text = text_of(made.output);
        if (row.macro.empty())
            check(!text.contains("3221225474") && !text.contains("cet_"),
                  "-fcf-protection=none", text);
        else
            check(text.contains(row.note) && text.contains(row.macro),
                  "-fcf-protection's note and macro", text);
    }
}

/* the paths in debug information, as clang shows them */
void debug_paths()
{
    vroom::Session session(no_machine());
    static constexpr std::string_view source =
        "int f(void) { return 1; }\n"
        "# 1 \"/home/x/h.h\"\n"
        "int g(void) { return 2; }\n";
    static constexpr std::array commands = {
        "clang -S -g -o - -fdebug-compilation-dir=/home/x "
        "-ffile-prefix-map=/home/x=/shown -fdebug-prefix-map=d/=other/ "
        "-ffile-prefix-map=d/e=late d/e/a.c",
        "clang++ -S -g -gdwarf-4 -o - -fdebug-compilation-dir=/home/x "
        "-fdebug-prefix-map=/home/x=/shown -fdebug-prefix-map=d/e=late "
        "d/e/a.c"};
    for (const char *command : commands) {
        const vroom::CompileResult made =
            given_compile(session, command, "d/e/a.c", source);
        const std::string_view text = text_of(made.output);
        check(text.contains("\"/shown\" \"late/a.c\"") &&
                  text.contains("h.h\"") && !text.contains("/home/x"),
              "the debug information's paths are mapped", text);
    }
    const vroom::CompileResult macro = given_compile(
        session, "clang -S -g -o - -fmacro-prefix-map=d/=other/ d/e/a.c",
        "d/e/a.c", source);
    check(text_of(macro.output).contains("\"d/e/a.c\"") &&
              !text_of(macro.output).contains("other/"),
          "-fmacro-prefix-map is not for debug information",
          text_of(macro.output));
    for (const char *name : {"/home/x/d/a.s", "d/a.s"}) {
        vroom::Storage storage;
        const vroom::CompileResult assembled = given_compile(
            session,
            storage
                .text_join({"clang -c -g -o - -fdebug-compilation-dir=/home/x "
                            "-ffile-prefix-map=/home/x=/shown ",
                            name})
                .data(),
            name, "    .text\n    ret\n# 1 \"/home/x/i/h.s\"\n    ret\n");
        const std::string_view object = text_of(assembled.output);
        check(object.contains("/shown") && !object.contains("/home/x"),
              "an assembler source's debug information too");
    }
}

void given_sources()
{
    vroom::Session session(no_machine());
    const vroom::CompileResult input =
        given_compile(session, "clang -x c -E -P -", "-", "int a = 1;\n");
    check(input.status == vroom::Status::Ok &&
              text_of(input.output).contains("int a = 1;"),
          "standard input is a given file");
    const vroom::CompileResult shown = given_compile(
        session,
        "clang -E -P -ffile-prefix-map=d/=all/ -fmacro-prefix-map=d/e/=late/ "
        "-ffile-prefix-map=no/=n/ d/e/a.c",
        "d/e/a.c", "__FILE__ __BASE_FILE__\n");
    check(text_of(shown.output).contains("\"late/a.c\""),
          "the last of several path prefixes that fits", text_of(shown.output));
    const vroom::CompileResult empty = given_compile(
        session, "clang++ -c -o made.o given.cc", "given.cc", "");
    check(empty.status == vroom::Status::Ok && output_exists("made.o"),
          "an empty source compiles");
    output_remove("made.o");
    const vroom::CompileResult assembled =
        given_compile(session, "clang -c -o made.o given.s", "given.s",
                      "    .text\n    ret\n");
    check(assembled.status == vroom::Status::Ok && output_exists("made.o"),
          "an assembler's source can be given");
    output_remove("made.o");
    const vroom::CompileResult wrong = given_compile(
        session, "clang -c -o made.o given.s", "given.s", "    no_such\n");
    check(wrong.status == vroom::Status::Failed &&
              wrong.diagnostics.has_error() && !output_exists("made.o"),
          "the assembler's errors are the job's");

    Prepared prepared(session, "clang -c -o made.o given.c");
    const std::array<vroom::GivenFile, 1> header = {
        {{.path = "other.h", .content = ""}}};
    prepared.job.place.given_files = {header.data(), header.data() + 1};
    check(session.compile(prepared.job).status == vroom::Status::Unimplemented,
          "a given header is refused, not left out");
}

/* one that stands on another, used, and used wrongly */
void precompiled_headers()
{
    vroom::Session session(no_machine());
    for (const char *line :
         {"clang++ -std=c++20 -DBEFORE -DGONE=1 -x c++-header @first.hh -o "
          "first.pch",
          "clang++ -std=c++20 -DBEFORE -DGONE=1 -include-pch first.pch -x "
          "c++-header @second.hh -o second.pch"}) {
        const Prepared header(session, line);
        const vroom::CompileResult made = session.compile(header.job);
        check(made.status == vroom::Status::Ok && made.output.empty(),
              "a header is precompiled", line);
    }
    /* (-DGONE is the headers' too, which undefined it; -DOWN is new) */
    static constexpr std::string_view text =
        "#ifdef GONE\n#error it is back\n#endif\n"
        "int size = sizeof(Second) + OWN;\n";
    const vroom::CompileResult used = given_compile(
        session,
        "clang++ -std=c++20 -DBEFORE -DGONE=1 -DOWN=1 -include-pch second.pch "
        "-fsyntax-only given.cc",
        "given.cc", text);
    check(used.status == vroom::Status::Ok &&
              used.diagnostics.all().empty(),
          "a source begins with its precompiled headers");
    bool is_read = false;
    for (const vroom::FileRead &file : used.dependencies.read)
        is_read = is_read || file.path.ends_with("second.pch");
    check(is_read, "it depends on them");

    struct Wrong {
        const char *line;
        std::string_view message;
    };
    for (const Wrong &wrong : std::to_array<Wrong>(
             {{.line = "clang++ -std=c++20 -DOWN=1 -DBEFORE=2 -include-pch "
                       "second.pch -fsyntax-only given.cc",
               .message = "('1') and the command line ('2')"},
              {.line = "clang++ -std=c++20 -DOWN=1 -O2 -include-pch "
                       "second.pch -fsyntax-only given.cc",
               .message = "OptimizationLevel differs"},
              {.line = "clang++ -std=c++20 -DOWN=1 -include-pch @first.hh "
                       "-fsyntax-only given.cc",
               .message = "input is not a PCH file"},
              {.line = "clang++ -std=c++20 -DOWN=1 -include-pch no.pch "
                       "-fsyntax-only given.cc",
               .message = "not found"}})) {
        const vroom::CompileResult refused =
            given_compile(session, wrong.line, "given.cc", text);
        check(refused.status == vroom::Status::Failed &&
                  message_find(refused, wrong.message),
              "a precompiled header that does not fit", wrong.line);
    }
    output_remove("first.pch");
    output_remove("second.pch");
}

void surroundings()
{
    vroom::Session session(no_machine());
    const Prepared absent(session, "clang -c -o made.o nowhere.c");
    check(session.compile(absent.job).status == vroom::Status::SystemFailed,
          "a source that is not there is no wrong program");

    output_remove("made.o");
    const Prepared unwritable(
        session, "clang @unit.c -c -o made.o -MD -MF nowhere/made.d");
    const vroom::CompileResult result = session.compile(unwritable.job);
    check(result.status == vroom::Status::SystemFailed &&
              result.diagnostics.has_error() && !output_exists("made.o"),
          "a depfile that cannot be written keeps the object back");

    vroom::Storage storage;
    const Prepared discarded(
        session, storage.text_join({"clang @unit.c -c -o ",
                                    std::string_view(port::NULL_DEVICE)}));
    check(session.compile(discarded.job).status == vroom::Status::Ok &&
              !port::path_access(port::NULL_DEVICE, port::ACCESS_EXISTS),
          "a device is written, not replaced");
    const Prepared probe(
        session, storage.text_join({"clang -x c -E -dM ",
                                    std::string_view(port::NULL_DEVICE)}));
    check(session.compile(probe.job).status == vroom::Status::Ok,
          "a device is a source");
}

void dependencies()
{
    vroom::Session session(no_machine());
    const Prepared prepared(session,
                            "clang -Inowhere @unit.c -c -o made.o");
    const vroom::CompileResult result = session.compile(prepared.job);
    check(result.dependencies.read.size() == 2 && result.time_used,
          "the source and its header were read, and the time");
    for (const vroom::FileRead &file : result.dependencies.read) {
        vroom::Storage storage;
        port::MappedFile mapping;
        port::FileStat information{};
        const char *path = storage.text_copy(file.path).data();
        check(port::file_map(path, &mapping, &information) &&
                  common::digest_xxh3(mapping.p, mapping.n) == file.digest,
              "a digest is of the file's bytes", file.path);
    }
    static constexpr std::string_view text =
        "#if __has_include(\"gone.h\")\n#include \"gone.h\"\n#endif\n";
    const vroom::CompileResult asked = given_compile(
        session, "clang -Inowhere -fsyntax-only given.c", "given.c", text);
    bool is_found = false;
    for (const std::string_view path : asked.dependencies.absent)
        is_found = is_found || path.ends_with("nowhere/gone.h");
    check(is_found && !asked.time_used,
          "a header that was looked for is named");
}

/* many at a time make what one at a time does */
void in_parallel()
{
    static constexpr auto lines = std::to_array<std::string_view>({
        "clang -O2 -g @unit.c -c",
        "clang++ -O2 -g @unit.cpp -c",
        "clang -O1 @unit.rs -c",
        "clang --target=aarch64-linux-gnu -O2 @unit.c -c",
        "clang --target=arm64-apple-darwin -O2 @unit.cpp -c",
        "clang --target=wasm32-unknown-emscripten -O2 @unit.c -c",
        "clang -Wall @wrong.c -c",
        "clang @x64.S -c",
    });
    static constexpr uint32_t rounds = 6;
    vroom::Session session(no_machine());
    vroom::Kept<vroom::CompileResult> alone;
    vroom::Kept<Prepared> prepared;
    for (const std::string_view line : lines) {
        Prepared &one = prepared.add(Prepared(session, line));
        one.job.source.outputs.main = {};
        alone.add(session.compile(one.job));
    }
    vroom::Executor executor(session);
    for (uint32_t i = 0; i < rounds * lines.size(); i++)
        executor.submit(
            i, prepared[i % static_cast<uint32_t>(lines.size())].job, nullptr);
    uint32_t count = 0;
    while (const auto ended = executor.wait_one()) {
        const size_t which = ended->id % lines.size();
        const vroom::CompileResult &first = alone[static_cast<uint32_t>(which)];
        check(ended->result.status == first.status &&
                  text_of(ended->result.output) == text_of(first.output) &&
                  ended->result.diagnostics.all().size() ==
                      first.diagnostics.all().size(),
              "a compile beside others gives the same", lines[which]);
        count++;
    }
    check(count == rounds * lines.size(), "each comes back");
}

/* what a session keeps is of the files, not of the jobs: a thousandth compile
   of a file takes no more memory than its second left */
void memory_stands_still()
{
    file_make("grows.h", "enum { million = 1'000'000 };\n"
                         "constexpr int plain() { return 'x'; } // 1'a\n");
    file_make("grows.cpp", "#include \"grows.h\"\n"
                           "#define JOIN(a, b) a##b\n"
                           "int JOIN(so, me)() { return 1'000 + million; }\n"
                           "const char *when = __DATE__, *at = __FILE__;\n");
    file_make("grows.c", "#include \"grows.h\"\n#define S(x) #x\n"
                         "const char *text = S(a b);\n");
    file_make("grows.S", "#define VALUE 3\n.long VALUE\n");
    static constexpr auto lines = std::to_array<std::string_view>({
        "clang++ -std=c++20 -DONE=1 -c grows.cpp",
        "clang -std=c2x -DONE=1 -Dconstexpr=static -c grows.c",
        "clang -c grows.S",
        "clang++ -std=c++20 -E -dD grows.cpp",
    });
    vroom::Session session(no_machine());
    for (const std::string_view line : lines) {
        Prepared prepared(session, line);
        prepared.job.source.outputs.main = {};
        size_t kept = 0;
        for (uint32_t round = 0; round < 8; round++) {
            check(session.compile(prepared.job).status == vroom::Status::Ok,
                  "it compiles", line);
            if (round == 1)
                kept = pp::memory_kept();
        }
        check(pp::memory_kept() == kept, "a compile again keeps nothing", line);
    }
}

/* threads are how a job is done, not what it gives */
void threads_change_nothing()
{
    vroom::Session one(no_machine());
    vroom::Session many({.job_threads = 4, .system = {.disk = false}});
    const Prepared prepared(one, "clang++ -std=c++20 -O2 -c @unit.cpp");
    vroom::CompileJob job = prepared.job;
    job.source.outputs.main = {};
    const vroom::CompileResult before = one.compile(job);
    const vroom::CompileResult after = many.compile(job);
    check(before.status == vroom::Status::Ok && !before.output.empty() &&
              text_of(before.output) == text_of(after.output),
          "the object is the same with four threads");
}

struct Order {
    const vroom::Plan *plan = nullptr;
    uint32_t next = 0;
    uint32_t wrong = 0;
};
void order_note(void *context, const vroom::CompileJob &job,
                const vroom::CompileResult &result)
{
    auto *order = static_cast<Order *>(context);
    if (&job != &order->plan->compiles[order->next++])
        order->wrong++;
    /* (the second alone is wrong) */
    if ((result.status == vroom::Status::Ok) == (order->next == 2))
        order->wrong++;
}

/* a command's sources, compiled at once, are reported as they were given */
void command_in_order()
{
    vroom::Session session(no_machine());
    file_make("bad.c", "int x = ;\n");
    file_make("small.c", "int y;\n");
    const Prepared prepared(session, "clang -std=c2x -Dconstexpr=static -c "
                                     "grows.c bad.c @unit.c small.c");
    const vroom::PreparedCommand &command = prepared.whole();
    Order order = {.plan = &command.plan};
    check(session.run(command, {.context = &order, .compiled = order_note}) ==
                  vroom::Status::Failed &&
              order.next == 4 && !order.wrong,
          "each source is reported in its place");
}

} // namespace

int main(int count, char **arguments)
{
    if (count > 3 && !strcmp(arguments[1], "--command")) {
        sources = "";
        outputs = arguments[2];
        List<char> line;
        for (int i = 3; i < count; i++) {
            line.append_range(std::string_view(arguments[i]));
            line.push_back(' ');
        }
        vroom::Session session({});
        same(session, text_of(line));
        return failures != 0;
    }
    if (count != 3) {
        fprintf(stderr, "usage: vroom-compile-test SOURCES OUTPUTS\n");
        return 2;
    }
    sources = arguments[1];
    outputs = arguments[2];
    port::path_make_directory(outputs);
    same_bytes();
    messages_are_records();
    messages_of_every_layer();
    expected_messages();
    groups_and_promotion();
    debug_paths();
    branch_protection();
    given_sources();
    precompiled_headers();
    surroundings();
    dependencies();
    in_parallel();
    memory_stands_still();
    threads_change_nothing();
    command_in_order();
    if (failures)
        fprintf(stderr, "compile-test: %d failed\n", failures);
    return failures != 0;
}
