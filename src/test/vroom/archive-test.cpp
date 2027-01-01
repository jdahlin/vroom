/*
 * archive-test.cpp: Session::archive.
 *
 * Purpose: an archive is right when it has the bytes that llvm-ar wrote for the
 * same members (recorded once, as digests), and when our linkers find their
 * members in it.
 * Boundary: whether an archive is read right is common/archive-reader's test
 * and the vlink suites' to say.
 *
 *   vroom-archive-test TESTS OUTPUTS    exit status 0: all hold.  TESTS is
 *                                       src/test
 *   vroom-archive-test --make gnu|thin|darwin|microsoft DIRECTORY OUTPUT FILE...
 *                                       one archive, to compare by hand
 */
#include <array>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

#include "common/archive-reader.h"
#include "common/digest.h"
#include "port/file.h"
#include "port/path.h"
#include "vroom/session.h"

namespace
{

int failures = 0;

void check(bool holds, std::string_view what, std::string_view more = {})
{
    if (holds)
        return;
    fprintf(stderr, "archive-test: failed: %.*s%s%.*s\n",
            static_cast<int>(what.size()), what.data(),
            more.empty() ? "" : ": ", static_cast<int>(more.size()), more.empty() ? "" : more.data());
    failures++;
}

template <class T> using List = common::Owned<common::vector<T>>;
using Names = common::VspanRange<const std::string_view>;
using vroom::ArchiveFormat;

const char *tests = nullptr;
const char *outputs = nullptr; /* whole */

void messages_print(const vroom::Diagnostics &diagnostics)
{
    for (const vroom::Diagnostic &one : diagnostics.all())
        fprintf(stderr, "  %.*s\n", static_cast<int>(one.message.size()),
                one.message.data());
}

/* ---- the bytes of llvm-ar ---- */

struct Recorded {
    ArchiveFormat format;
    std::string_view directory; /* below TESTS */
    std::array<std::string_view, 3> members;
    uint64_t digest;
};
/* XXH3-64 of what llvm-ar 23 writes: llvm-ar qcsD --format=... in DIRECTORY.
   To record again: --make, compared with cmp */
constexpr auto recorded = std::to_array<Recorded>({
    {.format = ArchiveFormat::Gnu, .directory = "vlink-opts", .members = {"a.o", "x.o", "../vroom/archive/text.txt"}, .digest = 0x891cb39f0ecf04b3},
    {.format = ArchiveFormat::Gnu, .directory = "vlink-pe-bad", .members = {"x.o", "imp.bin"}, .digest = 0x795c242042af3282},
    {.format = ArchiveFormat::Gnu, .directory = "vlink-wasm", .members = {"mismatch-other32.o", "a32.o"}, .digest = 0xb0fc9ddfd3386096},
    {.format = ArchiveFormat::Darwin, .directory = "vroom/archive", .members = {"mach.o", "mach-without-symbols.o"}, .digest = 0x5223c03d4500d27c},
    {.format = ArchiveFormat::Darwin, .directory = "vroom/archive", .members = {"mach-without-symbols.o"}, .digest = 0x0946c2f009d28f0b},
    {.format = ArchiveFormat::Darwin, .directory = "vroom/archive", .members = {"mach.o", "../archive/mach.o"}, .digest = 0x38a433bede306d57},
    {.format = ArchiveFormat::Microsoft, .directory = "vlink-pe-bad", .members = {"x.o", "imp.bin"}, .digest = 0xcdb7fa1936b3aae7},
    {.format = ArchiveFormat::Microsoft, .directory = "vlink-wasm", .members = {"mismatch-other32.o", "a32.o"}, .digest = 0x8150b5d7dc5392bb},
});

void recorded_bytes()
{
    vroom::Session session({});
    for (const Recorded &one : recorded) {
        vroom::Storage storage;
        List<std::string_view> members;
        for (const std::string_view member : one.members)
            if (!member.empty())
                members.push_back(member);
        const vroom::ArchiveResult result = session.archive(
            {.place = {.directory =
                           storage.text_join({tests, "/", one.directory})},
             .format = one.format,
             .members = members});
        if (result.status != vroom::Status::Ok) {
            check(false, "an archive is made", one.members[0]);
            messages_print(result.diagnostics);
            continue;
        }
        const uint64_t digest =
            common::digest_xxh3(result.output.data(), result.output.size());
        std::array<char, 24> text{};
        snprintf(text.data(), text.size(), "0x%016" PRIx64, digest);
        check(digest == one.digest, "llvm-ar's bytes",
              storage.text_join({one.directory, "/", one.members[0], " ",
                                 std::string_view(text.data())}));
        check(result.dependencies.read.size() == members.size(),
              "each member is a dependency");
    }
}

/* ---- names ---- */

vroom::GivenFile given(std::string_view path)
{
    return {.path = path, .content = "text\n"};
}

/* the names in a thin archive, by its path and its member's */
void thin_names()
{
    struct Case {
        std::string_view directory, output, member, name;
    };
    static constexpr auto cases = std::to_array<Case>({
        {.directory = "", .output = "x.a", .member = "o/a.o", .name = "o/a.o"},
        {.directory = "", .output = "x.a", .member = "./o//b/../a.o", .name = "o/a.o"},
        {.directory = "", .output = "lib/x.a", .member = "a.o", .name = "../a.o"},
        {.directory = "", .output = "lib/x.a", .member = "lib/o/a.o", .name = "o/a.o"},
        {.directory = "", .output = "lib/x.a", .member = "/whole/a.o", .name = "/whole/a.o"},
        {.directory = "", .output = "../lib/x.a", .member = "../a.o", .name = "../a.o"},
        {.directory = "", .output = "../lib/x.a", .member = "a.o", .name = ""},
        {.directory = "", .output = "/lib/x.a", .member = "a.o", .name = ""},
        {.directory = "OUT", .output = "OUT/lib/x.a", .member = "o/a.o", .name = "../o/a.o"},
        {.directory = "OUT", .output = "../x.a", .member = "a.o", .name = "OUT/a.o"},
    });
    vroom::Session session({});
    vroom::Storage storage;
    for (const Case &one : cases) {
        std::array<std::string_view, 4> texts = {one.directory, one.output,
                                                 one.member, one.name};
        for (std::string_view &text : texts)
            if (text.starts_with("OUT")) {
                text.remove_prefix(3);
                text = storage.text_join({outputs, text});
            }
        /* (only the names are looked at: an archive of a wanted name that
           cannot be written fails after them) */
        const vroom::GivenFile file = given(texts[2]);
        port::path_make_directory(
            storage.text_join({outputs, "/lib"}).data());
        const bool is_written = !one.directory.empty();
        const std::string_view output =
            is_written ? texts[1]
                       : storage.text_join({"no-such-directory/../", texts[1]});
        const vroom::ArchiveResult result = session.archive(
            {.place = {.directory = texts[0],
                       .given_files = {&file, &file + 1}},
             .output = one.output.starts_with('/') ? texts[1] : output,
             .members = {&texts[2], &texts[2] + 1},
             .thin = true});
        if (!is_written) {
            const bool is_refused = result.status == vroom::Status::Failed;
            check(is_refused == one.name.empty(),
                  "a member whose place is not known is refused", one.output);
            continue;
        }
        check(result.status == vroom::Status::Ok, "a thin archive is written",
              one.output);
        if (result.status != vroom::Status::Ok) {
            messages_print(result.diagnostics);
            continue;
        }
        const char *path =
            one.output.starts_with("OUT")
                ? texts[1].data()
                : storage.text_join({texts[0], "/", texts[1]}).data();
        {
            port::MappedFile mapping;
            port::FileStat information{};
            common::ArchiveCursor cursor{};
            common::ArchiveMember member{};
            check(port::file_map(path, &mapping, &information), "it is there");
            common::archive_cursor_init(&cursor, mapping.p, mapping.n);
            while (common::archive_member_next(&cursor, &member) &&
                   member.kind != common::ArchiveMemberKind::File)
                common::archive_cursor_advance(&cursor, &member);
            check(cursor.thin && member.name &&
                      std::string_view(member.name, member.name_length) ==
                          texts[3],
                  "a member is named from the archive's directory",
                  one.output);
        }
        port::path_remove(path);
    }
}

/* ---- what is refused ---- */

vroom::ArchiveResult given_archive(ArchiveFormat format,
                                   std::string_view content, bool thin = false)
{
    vroom::Session session({});
    static constexpr std::string_view name = "x.o";
    const vroom::GivenFile file = {.path = name, .content = content};
    return session.archive({.place = {.given_files = {&file, &file + 1}},
                            .format = format,
                            .output = thin ? "x.a" : "",
                            .members = {&name, &name + 1},
                            .thin = thin});
}

void refusals()
{
    using vroom::Status;
    vroom::Session session({});
    static constexpr std::string_view absent = "nowhere.o";
    const vroom::ArchiveResult missing =
        session.archive({.members = {&absent, &absent + 1}});
    check(missing.status == Status::SystemFailed &&
              missing.diagnostics.has_error() &&
              missing.dependencies.absent.size() == 1,
          "a member that is not there");
    check(given_archive(ArchiveFormat::Darwin, "", true).status ==
              Status::Failed,
          "a thin archive for macOS");
    check(given_archive(ArchiveFormat::Gnu, "!<arch>\n", true).status ==
              Status::Unimplemented,
          "an archive in a thin one");
    check(given_archive(ArchiveFormat::Gnu, "BC\xc0\xde....").status ==
              Status::Unimplemented,
          "LLVM's own objects");
    vroom::StopFlag stop;
    stop.request();
    check(session.archive({}, &stop).status == Status::Cancelled,
          "an archive that is stopped");
}

/* an object cut off anywhere: refused or taken, never read past its end (asan
   sees that) */
void damaged_objects()
{
    static constexpr auto files = std::to_array<std::string_view>(
        {"vlink-opts/a.o", "vlink-pe-bad/x.o", "vlink-wasm/a32.o",
         "vlink-pe-bad/imp.bin", "vroom/archive/mach.o"});
    for (const std::string_view name : files) {
        vroom::Storage storage;
        port::MappedFile mapping;
        port::FileStat information{};
        if (!port::file_map(storage.text_join({tests, "/", name}).data(),
                            &mapping, &information)) {
            check(false, "a test's file can be read", name);
            continue;
        }
        uint32_t refused = 0;
        for (size_t size = 0; size < mapping.n; size++) {
            List<char> part; /* (of its own, for asan) */
            const void *bytes = mapping.p;
            part.append_range(
                std::string_view(static_cast<const char *>(bytes), size));
            part.shrink_to_fit();
            refused += given_archive(ArchiveFormat::Gnu,
                                     {part.data(), part.size()})
                           .status == vroom::Status::Failed;
        }
        check(refused > 0, "an object that was cut off is refused", name);
        for (size_t at = 0; at < mapping.n; at++) {
            List<char> changed;
            const void *bytes = mapping.p;
            changed.append_range(
                std::string_view(static_cast<const char *>(bytes), mapping.n));
            changed[static_cast<uint32_t>(at)] = '\xff';
            const vroom::Status status =
                given_archive(ArchiveFormat::Microsoft,
                              {changed.data(), changed.size()})
                    .status;
            check(status == vroom::Status::Ok ||
                      status == vroom::Status::Failed ||
                      status == vroom::Status::Unimplemented,
                  "a changed object has an answer", name);
        }
    }
}

/* ---- into a link ---- */

/* an archive in memory, whose second member is what the first object needs */
void into_a_link()
{
    vroom::Session session({});
    vroom::Storage storage;
    const std::string_view directory =
        storage.text_join({tests, "/vlink-opts"});
    static constexpr std::string_view member = "x.o";
    for (const bool is_thin : {false, true}) {
        const std::string_view path =
            is_thin ? storage.text_join({outputs, "/thin.a"}) : "given.a";
        const vroom::ArchiveResult archive =
            session.archive({.place = {.directory = directory},
                             .output = is_thin ? path : std::string_view(),
                             .members = {&member, &member + 1},
                             .thin = is_thin});
        check(archive.status == vroom::Status::Ok, "an archive is made");
        messages_print(archive.diagnostics);
        const void *bytes = archive.output.data();
        const vroom::GivenFile file = {
            .path = path,
            .content = {static_cast<const char *>(bytes),
                        archive.output.size()}};
        const std::array<vroom::PlannedLinkInput, 2> inputs = {
            vroom::LinkInput{.text = "a.o"}, vroom::LinkInput{.text = path}};
        vroom::LinkJob job = {
            .place = {.directory = directory},
            .target = {.architecture = vroom::Architecture::A64},
            .inputs = {inputs.data(), inputs.data() + 2}};
        if (!is_thin)
            job.place.given_files = {&file, &file + 1};
        const std::string_view made = storage.text_join({outputs, "/made"});
        job.options.output = made;
        job.options.format = vroom::ElfLinkOptions{
            .linker_script = "../rt/link.ld", .interpreted = false};
        const vroom::LinkResult result = session.link(job, {});
        check(result.status == vroom::Status::Ok,
              "a linker finds what it needs in it", path);
        messages_print(result.diagnostics);
        port::path_remove(made.data());
        if (is_thin)
            port::path_remove(path.data());
    }
}

int make(int count, char **arguments)
{
    const std::string_view kind = arguments[2];
    ArchiveFormat format = ArchiveFormat::Gnu;
    if (kind == "darwin")
        format = ArchiveFormat::Darwin;
    else if (kind == "microsoft")
        format = ArchiveFormat::Microsoft;
    List<std::string_view> members;
    for (int i = 5; i < count; i++)
        members.push_back(arguments[i]);
    vroom::Session session({});
    const vroom::ArchiveResult result =
        session.archive({.place = {.directory = arguments[3]},
                         .format = format,
                         .output = arguments[4],
                         .members = members,
                         .thin = kind == "thin"});
    messages_print(result.diagnostics);
    return result.status != vroom::Status::Ok;
}

} // namespace

int main(int count, char **arguments)
{
    if (count > 4 && !strcmp(arguments[1], "--make"))
        return make(count, arguments);
    if (count != 3) {
        fprintf(stderr, "usage: vroom-archive-test TESTS OUTPUTS\n");
        return 2;
    }
    tests = arguments[1];
    outputs = arguments[2];
    port::path_make_directory(outputs);
    recorded_bytes();
    thin_names();
    refusals();
    damaged_objects();
    into_a_link();
    if (failures)
        fprintf(stderr, "archive-test: %d failed\n", failures);
    return failures != 0;
}
