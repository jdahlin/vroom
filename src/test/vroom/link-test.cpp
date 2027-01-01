/*
 * link-test.cpp: Session::link against the linkers it runs.
 *
 * Purpose: the library's link is right when a command line that goes through
 * the front end, the plan and the job gives the same file and messages as the
 * same words given to ld::ld_main: for vlink-opts' cases (ELF), and for each
 * other format with objects made here.  And what a command line has nothing
 * like: objects in memory, messages as records, dependencies, stages, and
 * programs that run.
 * Boundary: whether a linker is right is the vlink suites' to say.
 *
 *   vroom-link-test TESTS OUTPUTS    exit status 0: all hold.  TESTS is
 *                                    src/test
 *   vroom-link-test --command DIRECTORY clang++ a.o -o b
 *                                    one command, in DIRECTORY, with this
 *                                    machine's toolchain
 */
#include <array>
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>

#include "command/command.h"
#include "common/digest.h"
#include "ld/ld.h"
#include "port/file.h"
#include "port/path.h"
#include "port/process.h"
#include "port/task.h"
#include "vroom/kept.h"
#include "vroom/session.h"
#include "vroom/staged-link.h"

namespace
{

int failures = 0;

void check(bool holds, std::string_view what, std::string_view more = {})
{
    if (holds)
        return;
    fprintf(stderr, "link-test: failed: %.*s%s%.*s\n",
            static_cast<int>(what.size()), what.data(), more.empty() ? "" : ": ", static_cast<int>(more.size()), more.empty() ? "" : more.data());
    failures++;
}

template <class T> using List = common::Owned<common::vector<T>>;

const char *tests = nullptr;
const char *outputs = nullptr; /* whole */
constexpr int64_t build_time = 1700000000;

/* ---- files ---- */

std::string_view output_path(std::string_view name, vroom::Storage &storage)
{
    return storage.text_join({outputs, "/", name});
}

std::string_view text_of(const List<char> &bytes)
{
    return {bytes.data(), bytes.size()};
}

/* the file's bytes, taken away; false: there is none */
bool output_take(std::string_view name, List<char> &to)
{
    vroom::Storage storage;
    const char *path = output_path(name, storage).data();
    port::MappedFile mapping;
    port::FileStat information{};
    to.clear();
    if (!port::file_map(path, &mapping, &information))
        return false;
    const void *bytes = mapping.p;
    to.append_range(
        std::string_view(static_cast<const char *>(bytes), mapping.n));
    port::path_remove(path);
    return true;
}

void output_write(std::string_view name,
                  common::VspanRange<const uint8_t> bytes)
{
    vroom::Storage storage;
    const int file =
        port::file_create(output_path(name, storage).data(), 0666);
    check(file >= 0 &&
              port::file_write_all(file, bytes.begin(), bytes.size()),
          "an output can be written", name);
    if (file >= 0)
        port::file_close(file);
}

void words_split(std::string_view line, vroom::Storage &storage,
                 List<std::string_view> &words)
{
    while (!line.empty()) {
        size_t end = line.find(' ');
        if (end == line.npos)
            end = line.size();
        std::string_view word = line;
        word.remove_suffix(line.size() - end);
        if (!word.empty())
            words.push_back(storage.text_copy(word));
        line.remove_prefix(end == line.size() ? end : end + 1);
    }
}

/* ---- the two sides ---- */

/* a directory that ends in a "/", or is empty: the process's */
struct Line {
    std::string_view directory;
    std::string_view words;
};

struct Made {
    vroom::Status status = vroom::Status::Failed;
    bool is_linkers = true; /* false: refused before the linker had it */
    bool has_file = false;
    List<char> file;
    List<char> messages; /* one a line, without the program's name */
};

void stream_read(FILE *stream, List<char> &to)
{
    rewind(stream);
    std::array<char, 4096> part{};
    while (const size_t got = fread(part.data(), 1, part.size(), stream))
        to.append_range(std::string_view(part.data(), got));
    fclose(stream);
}

/* a linker's text as the records of the library have it */
void messages_plain(std::string_view text, List<char> &to)
{
    while (!text.empty()) {
        std::string_view line = text;
        const size_t end = text.find('\n');
        line.remove_suffix(text.size() - (end == text.npos ? text.size() : end));
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        for (const std::string_view start :
             {"vld: ", "vlink: ", "link: ", "wasm-ld: ", "error: ", "warning: ",
              ">>> "})
            if (line.starts_with(start))
                line.remove_prefix(start.size());
        if (line.empty())
            continue;
        to.append_range(line);
        to.push_back('\n');
    }
}

void linker_run(const Line &line, Made &made)
{
    vroom::Storage storage;
    List<std::string_view> words;
    words_split(line.words, storage, words);
    List<char *> arguments;
    for (const std::string_view word : words)
        arguments.push_back(const_cast<char *>(word.data()));
    arguments.push_back(nullptr);
    const port::Directory directory(storage.text_copy(line.directory).data());
    FILE *errors = tmpfile(), *output = tmpfile();
    if (!errors || !output) {
        check(false, "there are temporary files");
        return;
    }
    const int status = ld::ld_main(static_cast<int>(words.size()),
                                   arguments.data(), directory.dir(), errors,
                                   output);
    made.status = status ? vroom::Status::Failed : vroom::Status::Ok;
    List<char> text;
    stream_read(errors, text);
    fclose(output);
    messages_plain(text_of(text), made.messages);
    made.has_file = output_take("made", made.file);
}

void messages_add(const vroom::Diagnostics &diagnostics, List<char> &to)
{
    for (const vroom::Diagnostic &one : diagnostics.all()) {
        to.append_range(one.message);
        to.push_back('\n');
        for (const vroom::Diagnostic &note : one.notes) {
            to.append_range(note.message);
            to.push_back('\n');
        }
    }
}

/* a command, ready to run */
class Prepared
{
  public:
    Prepared(vroom::Session &session, command::Dialect dialect,
             const Line &line, std::string_view target)
    {
        List<std::string_view> words;
        words_split(line.words, storage, words);
        parsed = command::parse(dialect,
                                {.words = words,
                                 .directory = storage.text_copy(line.directory),
                                 .default_target = target,
                                 .resource_directory = "/vroom",
                                 .now = build_time});
        messages_add(parsed.diagnostics, messages);
        status = parsed.status;
        vroom::Invocation *invocation = parsed.invocation();
        if (status != vroom::Status::Ok || !invocation)
            return;
        command = session.prepare(std::move(*invocation));
        messages_add(command.diagnostics, messages);
        status = command.status;
    }
    vroom::LinkJob *link()
    {
        std::optional<vroom::LinkJob> &link = command.value.plan.link;
        return status == vroom::Status::Ok && link ? &*link : nullptr;
    }
    const vroom::CompileJob *compile() const
    {
        const vroom::Plan &plan = command.value.plan;
        return status == vroom::Status::Ok && !plan.compiles.empty()
                   ? &plan.compiles[0]
                   : nullptr;
    }

    vroom::Status status = vroom::Status::Failed;
    List<char> messages;

  private:
    vroom::Storage storage;
    command::ParsedCommand parsed;
    vroom::Result<vroom::PreparedCommand> command;
};

vroom::SessionOptions no_machine()
{
    return {.system = {.disk = false}};
}

void library_run(vroom::Session &session, command::Dialect dialect,
                 const Line &line, std::string_view target, Made &made)
{
    Prepared prepared(session, dialect, line, target);
    made.messages.append_range(text_of(prepared.messages));
    made.status = prepared.status;
    made.is_linkers = false;
    if (const vroom::LinkJob *job = prepared.link()) {
        const vroom::LinkResult result = session.link(*job, {});
        made.status = result.status;
        messages_add(result.diagnostics, made.messages);
        made.is_linkers = true;
    } else if (made.status == vroom::Status::Ok) {
        made.status = vroom::Status::InternalError;
    }
    made.has_file = output_take("made", made.file);
}

/* what differed is kept beside the outputs: differs-N.before and .after */
void difference_keep(std::string_view before, std::string_view after)
{
    static int number = 0;
    std::array<char, 40> name{};
    number++;
    const std::array<std::string_view, 2> texts = {before, after};
    for (size_t i = 0; i < texts.size(); i++) {
        snprintf(name.data(), name.size(), "differs-%d.%s", number,
                 i ? "after" : "before");
        const void *text = texts[i].data();
        const auto *bytes = static_cast<const uint8_t *>(text);
        output_write(name.data(), {bytes, bytes + texts[i].size()});
    }
    fprintf(stderr, "  differs-%d\n", number);
}

void same(const Made &before, const Made &after, std::string_view line)
{
    check((before.status == vroom::Status::Ok) ==
              (after.status == vroom::Status::Ok),
          "both sides link, or neither", line);
    check(before.has_file == after.has_file, "both sides have a file, or none",
          line);
    if (text_of(before.file) != text_of(after.file)) {
        check(false, "the files are the same", line);
        difference_keep(text_of(before.file), text_of(after.file));
    }
    /* (a front end says it in its own words) */
    if (after.is_linkers &&
        text_of(before.messages) != text_of(after.messages)) {
        check(false, "the messages are the same", line);
        difference_keep(text_of(before.messages), text_of(after.messages));
    }
}

/* ---- ELF: vlink-opts' cases ---- */

void file_text(const char *path, List<char> &to)
{
    port::MappedFile mapping;
    port::FileStat information{};
    if (!port::file_map(path, &mapping, &information)) {
        check(false, "a test's file can be read", path);
        return;
    }
    const void *bytes = mapping.p;
    to.append_range(
        std::string_view(static_cast<const char *>(bytes), mapping.n));
}

std::string_view part_take(std::string_view &rest, char end)
{
    std::string_view part = rest;
    const size_t at = rest.find(end);
    part.remove_suffix(rest.size() - (at == rest.npos ? rest.size() : at));
    rest.remove_prefix(at == rest.npos ? rest.size() : at + 1);
    return part;
}

void elf_cases()
{
    vroom::Session session(no_machine());
    vroom::Storage storage;
    const std::string_view directory =
        storage.text_join({tests, "/vlink-opts"});
    List<char> cases;
    file_text(storage.text_join({directory, "/cases.txt"}).data(), cases);
    uint32_t compared = 0;
    for (std::string_view rest = text_of(cases); !rest.empty();) {
        std::string_view one = part_take(rest, '\n');
        const std::string_view name = part_take(one, '|');
        const std::string_view kind = part_take(one, '|');
        /* (vobjcopy's, questions, and response files: a parser reads none) */
        if (kind.empty() || kind == "add" || kind == "ver" ||
            one.contains('@'))
            continue;
        if (name == "format-binary-no-machine") /* (a request names one) */
            continue;
        const bool is_image = kind == "img" || kind == "imgmsg";
        const Line line = {
            .directory = directory,
            .words = storage.text_join({"ld.vlink ",
                                        is_image ? "-T ../rt/link.ld " : "",
                                        one, " -o ", outputs, "/made"})};
        Made before, after;
        linker_run(line, before);
        library_run(session, command::Dialect::GnuLinker, line,
                    kind == "dyn" ? "x86_64-linux-gnu" : "aarch64-linux-gnu",
                    after);
        same(before, after, line.words);
        compared++;
    }
    check(compared > 100, "there are cases");
}

/* compressed debug sections give what the same object without them does, and
   that has the debug information: vlink-opts/compressed/debug.c */
void debug_compressed()
{
    vroom::Storage storage;
    const std::string_view directory =
        storage.text_join({tests, "/vlink-opts/compressed"});
    std::array<Made, 4> made;
    static constexpr std::array<std::string_view, 4> inputs = {
        "plain.o", "zlib.o", "-r plain.o", "-r zlib.o"};
    for (size_t i = 0; i < inputs.size(); i++) {
        linker_run({.directory = directory,
                    .words = storage.text_join(
                        {"ld.vlink ", inputs[i], " -o ", outputs, "/made"})},
                   made[i]);
        check(made[i].status == vroom::Status::Ok && made[i].messages.empty(),
              inputs[i], text_of(made[i].messages));
    }
    for (size_t i = 0; i < made.size(); i += 2)
        check(!made[i].file.empty() &&
                  text_of(made[i].file).contains("nodes_sum") &&
                  text_of(made[i].file).contains(".debug_info") &&
                  text_of(made[i].file) == text_of(made[i + 1].file),
              "compressed debug sections are linked as what they hold");
}

/* .dynsym has the names of one .gnu.hash bucket in .symtab's order.  They were in the order in which the linker had
   met them, which depends on its threads: a link on a busy machine gave another file.  --wrap meets a name early
   without any threads */
void dynamic_symbols_ordered()
{
    using namespace std::string_view_literals;
    vroom::Storage storage;
    Made made;
    linker_run({.directory = storage.text_join({tests, "/vlink-opts"}),
                .words = storage.text_join(
                    {"ld.vlink -pie -E --wrap=foo wrap/start.o wrap/def.o "
                     "wrap/wrap.o -o ",
                     outputs, "/made"})},
               made);
    constexpr std::string_view names =
        "\0_start\0__wrap_foo\0data\0own\0foo\0"sv;
    const std::string_view file = text_of(made.file);
    const size_t first = file.find(names);
    check(first != file.npos && file.find(names, first + 1) != file.npos,
          "the dynamic symbols are in the symbol table's order",
          text_of(made.messages));
}

/* ---- the other formats, and objects in memory ---- */

constexpr std::string_view main_text =
    "extern int part_value;\n"
    "int part(int x);\n"
    "static int table[4] = {1, 2, 3, 4};\n"
    "int start(void) { return part(table[2]) + part_value; }\n"
    "#ifdef __APPLE__\n"
    "int main(void) { return start() == 9 ? 0 : 1; }\n"
    "#endif\n";
constexpr std::string_view part_text =
    "int part_value = 3;\n"
    "int part(int x) { return x * 2; }\n";

struct Object {
    List<uint8_t> bytes;
    vroom::ObjectInput input(std::string_view name) const
    {
        return {.name = name, .contents = bytes};
    }
};

void object_make(vroom::Session &session, std::string_view target,
                 std::string_view text, Object &to)
{
    vroom::Storage storage;
    const std::string_view words =
        storage.text_join({"clang -O1 --target=", target, " -c given.c"});
    Prepared prepared(session, command::Dialect::Clang,
                      {.directory = outputs, .words = words}, target);
    const vroom::CompileJob *planned = prepared.compile();
    if (!planned) {
        check(false, "a compile can be planned", target);
        return;
    }
    vroom::CompileJob job = *planned;
    const vroom::GivenFile file = {.path = job.source.path, .content = text};
    job.place.given_files = {&file, &file + 1};
    job.source.outputs.main = {};
    vroom::CompileResult result = session.compile(job);
    check(result.status == vroom::Status::Ok, "a unit compiles", target);
    to.bytes = std::move(result.output);
}

struct Format {
    std::string_view target;
    std::string_view library; /* clang's words, and the linker's */
    std::string_view linker;
    std::string_view inputs = " main.o part.o";
    bool sdk = false; /* it needs one, by its whole path */
};
constexpr auto formats = std::to_array<Format>({
    {.target = "x86_64-linux-gnu",
     .library = "clang -nostdlib -no-pie -Wl,-e,start",
     .linker = "ld.vlink -m elf_x86_64 --eh-frame-hdr "
               "-dynamic-linker /lib64/ld-linux-x86-64.so.2 -e start -o made"},
    {.target = "aarch64-linux-gnu",
     .library = "clang -nostdlib -static -Wl,-e,start -s",
     .linker = "ld.vlink -m aarch64linux -static --eh-frame-hdr "
               "-s -e start -o made"},
    {.target = "x86_64-w64-mingw32",
     .library = "clang -nostdlib -Wl,-e,start",
     .linker = "vlink -m i386pep -Bdynamic -e start -o made"},
    {.target = "x86_64-w64-mingw32",
     .library = "clang -nostdlib -shared -mwindows -Wl,-e,start -Wl,-s",
     .linker = "vlink -m i386pep --shared --subsystem windows -e start -s "
               "-o made"},
    {.target = "x86_64-pc-windows-msvc",
     .library = "clang -nostdlib -mconsole -Wl,-e,start",
     .linker = "link /nologo /machine:x64 /entry:start /subsystem:console "
               "/out:made"},
    {.target = "x86_64-pc-windows-msvc",
     .library = "clang -nostdlib -g -Wl,-e,start -s",
     .linker = "link /nologo /machine:x64 /entry:start -s /out:made"},
    {.target = "wasm32-wasi",
     .library = "clang -nostdlib -Wl,-e,start",
     .linker = "wasm-ld -m wasm32 -e start -o made"},
    {.target = "wasm32-wasi",
     .library = "clang -nostdlib -Wl,-e,start -Wl,--no-gc-sections -s",
     .linker = "wasm-ld -m wasm32 -e start --no-gc-sections --strip-all "
               "-o made"},
    {.target = "arm64-apple-macos13",
     .library = "clang",
     .linker = "ld.vlink -arch arm64 -o made",
     .sdk = true},
});

common::VspanRange<const uint8_t> bytes_of(std::string_view text)
{
    const void *bytes = text.data();
    const auto *begin = static_cast<const uint8_t *>(bytes);
    return {begin, begin + text.size()};
}

/* the least of an SDK that a program links with */
void sdk_make()
{
    vroom::Storage storage;
    for (const std::string_view name : {"sdk", "sdk/usr", "sdk/usr/lib"})
        port::path_make_directory(output_path(name, storage).data());
    output_write("sdk/usr/lib/libSystem.B.tbd",
                 bytes_of("--- !tapi-tbd\n"
                          "tbd-version: 4\n"
                          "targets: [ arm64-macos ]\n"
                          "install-name: '/usr/lib/libSystem.B.dylib'\n"
                          "...\n"));
    output_write("sdk/SDKSettings.json", bytes_of(R"({"Version":"13.0"})"));
}

/* `Object`s from memory: each File input gets the one of its name */
vroom::LinkResult objects_link(vroom::Session &session,
                               const vroom::LinkJob &job, const Object &main,
                               const Object &part)
{
    List<vroom::LinkObject> objects;
    for (const vroom::PlannedLinkInput &input : job.inputs) {
        const auto *file = std::get_if<vroom::LinkInput>(&input);
        vroom::LinkObject object;
        if (file && file->text == "main.o")
            object = main.input(file->text);
        else if (file && file->text == "part.o")
            object = part.input(file->text);
        objects.push_back(object);
    }
    return session.link(job, objects);
}

void other_formats()
{
    sdk_make();
    vroom::Session session({});
    for (const Format &format : formats) {
        vroom::Storage storage;
        Object main, part;
        object_make(session, format.target, main_text, main);
        object_make(session, format.target, part_text, part);
        output_write("main.o", main.bytes);
        output_write("part.o", part.bytes);
        Made before, from_disk, from_memory;
        linker_run({.directory = outputs,
                    .words = storage.text_join(
                        {format.linker, format.sdk ? " -syslibroot " : "",
                         format.sdk ? output_path("sdk", storage) : "",
                         format.inputs})},
                   before);
        check(before.status == vroom::Status::Ok, "the linker's words link",
              text_of(before.messages));
        const Line line = {.directory = outputs,
                           .words = storage.text_join(
                               {format.library, " --target=", format.target,
                                format.sdk ? " -isysroot " : "",
                                format.sdk ? output_path("sdk", storage) : "",
                                " -o made", format.inputs})};
        library_run(session, command::Dialect::Clang, line, format.target,
                    from_disk);
        same(before, from_disk, line.words);

        List<char> taken;
        output_take("main.o", taken);
        output_take("part.o", taken);
        Prepared prepared(session, command::Dialect::Clang, line,
                          format.target);
        if (vroom::LinkJob *job = prepared.link()) {
            const vroom::LinkResult result =
                objects_link(session, *job, main, part);
            from_memory.status = result.status;
            messages_add(result.diagnostics, from_memory.messages);
        }
        from_memory.has_file = output_take("made", from_memory.file);
        same(before, from_memory, line.words);
    }
}

/* ---- what a command line has nothing like ---- */

constexpr std::string_view elf_target = "x86_64-linux-gnu";

void messages_are_records()
{
    vroom::Session session(no_machine());
    Object main;
    object_make(session, elf_target, main_text, main);
    Prepared prepared(session, command::Dialect::Clang,
                      {.directory = outputs,
                       .words = "clang -nostdlib -o made main.o"},
                      elf_target);
    vroom::LinkJob *job = prepared.link();
    if (!job) {
        check(false, "a link can be planned");
        return;
    }
    const vroom::LinkResult result = objects_link(session, *job, main, {});
    List<char> file;
    check(result.status == vroom::Status::Failed && !output_take("made", file),
          "a wrong program has failed, and leaves no file");
    bool is_found = false;
    for (const vroom::Diagnostic &one : result.diagnostics.all())
        is_found = is_found ||
                   (one.severity == vroom::Severity::Error &&
                    one.message == "undefined symbol: part" &&
                    !one.notes.empty() && one.notes[0].message.contains("main.o"));
    check(is_found, "an undefined symbol says who uses it");
    const vroom::LinkResult absent = session.link(*job, {});
    check(absent.status == vroom::Status::SystemFailed &&
              absent.dependencies.absent.size() == 1 &&
              absent.dependencies.absent[0] == "main.o",
          "an input that is not there is no wrong program");
}

/* a compile's object has the name of its source, and may share it */
void compiled_inputs()
{
    vroom::Session session(no_machine());
    Object main, part;
    object_make(session, elf_target, main_text, main);
    object_make(session, elf_target, part_text, part);
    vroom::Storage storage;
    Prepared prepared(
        session, command::Dialect::Clang,
        {.directory = outputs,
         .words = "clang -nostdlib -Wl,-e,start -o made a/unit.c b/unit.c"},
        elf_target);
    vroom::LinkJob *job = prepared.link();
    if (!job || job->inputs.size() != 2) {
        check(false, "a program of two sources has two inputs");
        return;
    }
    const std::array<vroom::LinkObject, 2> objects = {main.input("unit.c"),
                                                      part.input("unit.c")};
    const vroom::LinkResult result =
        session.link(*job, {objects.data(), objects.data() + 2});
    List<char> at_once, in_stages;
    check(result.status == vroom::Status::Ok && output_take("made", at_once) &&
              result.dependencies.read.empty(),
          "two objects of one name link, and are no files");

    vroom::StagedLink staged(session, *job);
    vroom::Diagnostics diagnostics;
    check(staged.object_add(1, *objects[1], diagnostics) ==
              vroom::Status::Ok,
          "the second object can be first");
    check(staged.finish().status == vroom::Status::Failed,
          "a link without an object fails");
    check(staged.object_add(0, *objects[0], diagnostics) ==
              vroom::Status::Ok,
          "and gets it later");
    check(staged.finish().status == vroom::Status::Ok &&
              output_take("made", in_stages) &&
              text_of(at_once) == text_of(in_stages),
          "the order in which objects come changes nothing");
}

void dependencies()
{
    vroom::Session session(no_machine());
    vroom::Storage storage;
    const std::string_view directory =
        storage.text_join({tests, "/vlink-opts"});
    Prepared prepared(
        session, command::Dialect::GnuLinker,
        {.directory = directory,
         .words = storage.text_join(
             {"ld.vlink -T ../rt/link.ld -Lnowhere -Llib a.o -lx -o ", outputs,
              "/made"})},
        "aarch64-linux-gnu");
    vroom::LinkJob *job = prepared.link();
    if (!job) {
        check(false, "a link can be planned");
        return;
    }
    const vroom::LinkResult result = session.link(*job, {});
    static constexpr auto read = std::to_array<std::string_view>(
        {"../rt/link.ld", "a.o", "lib/libx.a"});
    check(result.status == vroom::Status::Ok &&
              result.dependencies.read.size() == read.size(),
          "the script, the object and the library were read");
    for (uint32_t i = 0;
         i < read.size() && result.dependencies.read.size() == read.size();
         i++) {
        const vroom::FileRead &file = result.dependencies.read[i];
        List<char> bytes;
        file_text(storage.text_join({directory, "/", read[i]}).data(), bytes);
        check(file.path == read[i] &&
                  file.digest ==
                      common::digest_xxh3(bytes.data(), bytes.size()),
              "a file that was read has its bytes' digest", read[i]);
    }
    bool is_found = false;
    for (const std::string_view path : result.dependencies.absent)
        is_found = is_found || path == "nowhere/libx.a";
    check(is_found, "a library that came earlier would be another");

    List<char> usual, given;
    output_take("made", usual);
    List<char> archive;
    file_text(storage.text_join({directory, "/lib/libx.a"}).data(), archive);
    const vroom::GivenFile file = {.path = "nowhere/libx.a",
                                   .content = text_of(archive)};
    job->place.given_files = {&file, &file + 1};
    const vroom::LinkResult again = session.link(*job, {});
    check(again.status == vroom::Status::Ok && output_take("made", given) &&
              text_of(usual) == text_of(given) &&
              again.dependencies.read.size() == 3 &&
              again.dependencies.read[2].path == "nowhere/libx.a",
          "a given library is found where it would be");
}

void what_is_refused()
{
    vroom::Session session(no_machine());
    static constexpr auto lines = std::to_array<std::string_view>({
        "clang -nostdlib -Wl,-u,name -o made main.o",
        "clang -nostdlib -static-pie -o made main.o",
        "clang -nostdlib -Wl,-z,execstack -o made main.o",
        "clang -nostdlib --target=wasm32-wasi -r -o made main.o",
    });
    for (const std::string_view words : lines) {
        Made made;
        library_run(session, command::Dialect::Clang,
                    {.directory = outputs, .words = words}, elf_target, made);
        check(made.status == vroom::Status::Unimplemented && !made.has_file,
              "what is not written is refused", words);
    }
}

/* links of every format beside each other */
struct Beside {
    vroom::Session session = vroom::Session({});
    std::atomic<int> wrong = 0;
};

void beside_run(void *context, size_t which)
{
    auto &beside = *static_cast<Beside *>(context);
    const Format &format = formats[which % formats.size()];
    vroom::Storage storage;
    std::array<char, 24> number{};
    snprintf(number.data(), number.size(), "%zu", which);
    const std::string_view name =
        storage.text_join({"beside-", std::string_view(number.data())});
    Object main, part;
    object_make(beside.session, format.target, main_text, main);
    object_make(beside.session, format.target, part_text, part);
    Prepared prepared(beside.session, command::Dialect::Clang,
                      {.directory = outputs,
                       .words = storage.text_join(
                           {format.library, " --target=", format.target,
                            format.sdk ? " -isysroot " : "",
                            format.sdk ? output_path("sdk", storage) : "",
                            " -o ", name, format.inputs})},
                      format.target);
    const vroom::LinkJob *job = prepared.link();
    List<char> file;
    if (!job ||
        objects_link(beside.session, *job, main, part).status !=
            vroom::Status::Ok ||
        !output_take(name, file))
        beside.wrong++;
}

void in_parallel()
{
    Beside beside;
    port::task_parallel_for(formats.size() * 6, 6, beside_run, &beside, 0);
    check(beside.wrong == 0, "links beside others work");
}

/* ---- programs that run ---- */

/* the compiler's own headers, without "include" */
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

void prepared_print(void * /*context*/, const vroom::Diagnostics &diagnostics)
{
    for (const vroom::Diagnostic &one : diagnostics.all())
        fprintf(stderr, "  %.*s\n", static_cast<int>(one.message.size()),
                one.message.data());
}
void compiled_print(void *context, const vroom::CompileJob & /*job*/,
                    const vroom::CompileResult &result)
{
    prepared_print(context, result.diagnostics);
}
void linked_print(void *context, const vroom::LinkJob & /*job*/,
                  const vroom::LinkResult &result)
{
    prepared_print(context, result.diagnostics);
}

vroom::Status command_run(vroom::Session &session, std::string_view directory,
                          std::string_view words)
{
    vroom::Storage storage;
    List<std::string_view> split;
    words_split(words, storage, split);
    command::ParsedCommand parsed = command::parse(
        command::Dialect::Clang, {.words = split,
                                  .directory = directory,
                                  .default_target = elf_target,
                                  .resource_directory = resource_directory(),
                                  .now = build_time});
    prepared_print(nullptr, parsed.diagnostics);
    vroom::Invocation *invocation = parsed.invocation();
    if (!invocation)
        return parsed.status;
    const vroom::Result<vroom::PreparedCommand> prepared =
        session.prepare(std::move(*invocation));
    prepared_print(nullptr, prepared.diagnostics);
    if (prepared.status != vroom::Status::Ok)
        return prepared.status;
    return session.run(prepared.value,
                       {.compiled = compiled_print, .linked = linked_print});
}

#if defined(__linux__) && defined(__x86_64__)
constexpr std::string_view c_program =
    "#include <stdio.h>\n"
    "#include <string.h>\n"
    "int main(void) { char text[8]; snprintf(text, sizeof text, \"%d\", 42);\n"
    "return strcmp(text, \"42\"); }\n";
constexpr std::string_view cxx_program =
    "#include <stdexcept>\n"
    "#include <string>\n"
    "int main() { std::string text(30, 'x');\n"
    "try { throw std::runtime_error(text); }\n"
    "catch (const std::exception &e) { return text != e.what(); } }\n";

void native_program(vroom::Session &session, std::string_view words,
                    std::string_view source, std::string_view text)
{
    vroom::Storage storage;
    output_write(source, bytes_of(text));
    const vroom::Status status = command_run(session, outputs, words);
    check(status == vroom::Status::Ok, "a program is made", words);
    if (status != vroom::Status::Ok)
        return;
    const char *path = output_path("program", storage).data();
    std::array<char *, 2> arguments = {const_cast<char *>(path), nullptr};
    check(port::process_run_in(path, arguments.data(), outputs, 2) == 0,
          "and it runs", words);
}

void native_programs()
{
    vroom::Session session({});
    native_program(session, "clang program.c -o program", "program.c",
                   c_program);
    native_program(session, "clang -static program.c -o program", "program.c",
                   c_program);
    native_program(session, "clang++ -O2 program.cc -o program", "program.cc",
                   cxx_program);
}
#endif

} // namespace

int main(int count, char **arguments)
{
    if (count > 3 && !strcmp(arguments[1], "--command")) {
        List<char> line;
        for (int i = 3; i < count; i++) {
            line.append_range(std::string_view(arguments[i]));
            line.push_back(' ');
        }
        vroom::Session session({});
        return command_run(session, arguments[2], text_of(line)) !=
               vroom::Status::Ok;
    }
    if (count != 3) {
        fprintf(stderr, "usage: vroom-link-test TESTS OUTPUTS\n");
        return 2;
    }
    tests = arguments[1];
    outputs = arguments[2];
    port::path_make_directory(outputs);
    setenv("SOURCE_DATE_EPOCH", "1700000000", 1); /* (vlink's -m i386pep) */
    elf_cases();
    debug_compressed();
    dynamic_symbols_ordered();
    other_formats();
    messages_are_records();
    compiled_inputs();
    dependencies();
    what_is_refused();
    in_parallel();
#if defined(__linux__) && defined(__x86_64__)
    native_programs();
#endif
    if (failures)
        fprintf(stderr, "link-test: %d failed\n", failures);
    return failures != 0;
}
