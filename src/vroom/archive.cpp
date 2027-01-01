/*
 * archive.cpp: an archive job (archive.h).
 *
 *   members_read -> names_make -> the symbol tables, whose size says where the
 *   members will be -> the members
 *
 * The bytes are those of `llvm-ar qcsD`: no times, owners or modes of files.
 */
#include "archive.h"

#include <algorithm>
#include <array>
#include <inttypes.h>
#include <stdio.h>

#include "common/archive-reader.h"
#include "common/bytes.h"
#include "common/hash-table.h"
#include "object-symbols.h"
#include "output-files.h"
#include "path.h"

namespace vroom
{

namespace
{
constexpr uint32_t header_size = common::VarchiveHeaderSize;

struct Member {
    std::string_view path;
    std::string_view contents;
    std::string_view name;  /* in the archive */
    uint32_t long_name = 0; /* its place in the table of these */
    uint32_t first_symbol = 0, symbol_end = 0; /* in Archive::symbols */
    uint64_t offset = 0;                       /* of its header */
    uint32_t time = 0; /* no time: Darwin's tell members of one name apart */
};

struct Archive {
    const ArchiveJob &job;
    ArchiveResult &result;
    Files files;
    Storage storage;
    List<Member> members;
    List<std::string_view> symbols; /* by member */
    List<char> long_names;
    List<uint8_t> bytes;
    bool has_object = false;

    Archive(const ArchiveJob &its_job, ArchiveResult &its_result)
        : job(its_job), result(its_result),
          files({.directory = its_job.place.directory,
                 .given = its_job.place.given_files})
    {
    }
};
} // namespace

/* ---- the members ---- */

static Status member_read(Archive &archive, std::string_view path)
{
    Status status = Status::Ok;
    const auto contents =
        archive.files.read(path, status, archive.result.diagnostics);
    if (status != Status::Ok)
        return status;
    if (!contents) {
        return refuse(archive.result.diagnostics, Status::SystemFailed,
                      "archive", {path, ": no such file"});
    }
    if (archive.job.thin &&
        common::archive_format_detect(contents->data(), contents->size()) !=
            common::ArchiveFormat::None)
        return unimplemented(archive.result.diagnostics,
                             "an archive as a member of a thin one");
    Member member = {.path = path,
                     .contents = *contents,
                     .first_symbol = archive.symbols.size()};
    switch (object_symbols_read(*contents, archive.storage, archive.symbols)) {
    case ObjectReading::Read:
        archive.has_object = true;
        break;
    case ObjectReading::NoObject:
        break;
    case ObjectReading::Damaged:
        return refuse(archive.result.diagnostics, Status::Failed, "archive",
                      {path, ": damaged object file"});
    case ObjectReading::Unsupported:
        return unimplemented(
            archive.result.diagnostics,
            archive.storage.text_join(
                {"reading the symbols of this kind of object file (", path,
                 ")"}));
    }
    member.symbol_end = archive.symbols.size();
    archive.members.push_back(member);
    return Status::Ok;
}

/* ---- their names ---- */

/* the parts of a path, without "." and what ".." takes back */
static void path_parts(std::string_view path, List<std::string_view> &parts)
{
    while (!path.empty()) {
        std::string_view part = path;
        const size_t end = path.find('/');
        if (end != path.npos)
            part.remove_suffix(path.size() - end);
        path.remove_prefix(end == path.npos ? path.size() : end + 1);
        if (part.empty() || part == ".")
            continue;
        if (part == ".." && !parts.empty() && parts.back() != "..")
            parts.pop_back();
        else
            parts.push_back(part);
    }
}

/* a member's path as seen from the archive's directory: where a linker looks.
   Empty: only the process knows */
static std::string_view thin_name(Archive &archive, std::string_view path)
{
    if (path_is_whole(path))
        return path;
    const std::string_view directory = archive.job.place.directory;
    const std::string_view output = archive.job.output;
    const bool is_known = path_is_whole(directory);
    List<std::string_view> from, to;
    if (path_is_whole(output)) {
        if (!is_known)
            return {};
        path_parts(directory, to);
    }
    path_parts(output, from);
    if (!from.empty())
        from.pop_back(); /* the archive's own name */
    path_parts(path, to);
    uint32_t common_count = 0;
    while (common_count < from.size() && common_count + 1 < to.size() &&
           from[common_count] == to[common_count])
        common_count++;
    List<char> name;
    for (uint32_t i = common_count; i < from.size(); i++) {
        /* (the name of the directory above is not known) */
        if (from[i] == "..")
            return is_known ? archive.storage.text_join({directory, "/", path})
                            : std::string_view();
        name.append_range(std::string_view("../"));
    }
    for (uint32_t i = common_count; i < to.size(); i++) {
        if (i > common_count)
            name.push_back('/');
        name.append_range(to[i]);
    }
    return archive.storage.text_copy({name.data(), name.size()});
}

static std::string_view file_name(std::string_view path)
{
    const size_t slash = path.rfind('/');
    if (slash != path.npos)
        path.remove_prefix(slash + 1);
    return path;
}

static bool is_long(const Archive &archive, const Member &member)
{
    return archive.job.thin || member.name.size() > 15; /* and a '/' */
}

/* ld64's debug map names an object by the archive, its name and its time */
static void times_make(Archive &archive)
{
    common::Owned<common::unordered_map<common::StringKey, uint32_t>> next;
    for (Member &member : archive.members) {
        const auto key = common::string_key(
            member.name.data(), static_cast<uint32_t>(member.name.size()));
        member.time = ++next[key];
    }
    for (Member &member : archive.members) {
        const auto key = common::string_key(
            member.name.data(), static_cast<uint32_t>(member.name.size()));
        if (next[key] == 1)
            member.time = 0;
    }
}

static Status names_make(Archive &archive)
{
    const bool is_microsoft = archive.job.format == ArchiveFormat::Microsoft;
    common::Owned<common::unordered_map<common::StringKey, uint32_t>> met;
    for (Member &member : archive.members) {
        member.name = archive.job.thin ? thin_name(archive, member.path)
                                       : file_name(member.path);
        if (member.name.empty())
            return refuse(archive.result.diagnostics, Status::Failed, "archive",
                          {member.path, ": its place cannot be told from the "
                                        "archive's: the job names no whole "
                                        "directory"});
        if (archive.job.format == ArchiveFormat::Darwin ||
            !is_long(archive, member))
            continue;
        const auto [entry, is_new] = met.try_emplace(
            common::string_key(member.name.data(),
                               static_cast<uint32_t>(member.name.size())),
            archive.long_names.size());
        member.long_name = entry->second;
        if (!is_new)
            continue;
        archive.long_names.append_range(member.name);
        archive.long_names.append_range(is_microsoft ? std::string_view("\0", 1)
                                                     : std::string_view("/\n"));
    }
    if (archive.long_names.size() % 2)
        archive.long_names.push_back('\n');
    return Status::Ok;
}

/* ---- writing ---- */

static void zeros_add(Archive &archive, uint64_t count)
{
    for (uint64_t i = 0; i < count; i++)
        archive.bytes.push_back(0);
}
static void text_add(Archive &archive, std::string_view text)
{
    const void *begin = text.data();
    const auto *bytes = static_cast<const uint8_t *>(begin);
    archive.bytes.append_range(
        common::VspanRange<const uint8_t>(bytes, bytes + text.size()));
}
static void name_add(Archive &archive, std::string_view name)
{
    text_add(archive, name);
    archive.bytes.push_back(0);
}
template <class T, T (*Order)(T)>
static void number_add(Archive &archive, uint64_t value)
{
    const T ordered = Order(static_cast<T>(value));
    std::array<uint8_t, sizeof(T)> bytes{};
    memcpy(bytes.data(), &ordered, sizeof(T));
    archive.bytes.append_range(common::VspanRange<const uint8_t>(
        bytes.data(), bytes.data() + bytes.size()));
}
constexpr auto big32_add = number_add<uint32_t, common::vbytes_big_<uint32_t>>;
constexpr auto little32_add =
    number_add<uint32_t, common::vbytes_little_<uint32_t>>;
constexpr auto little16_add =
    number_add<uint16_t, common::vbytes_little_<uint16_t>>;

static void header_add(Archive &archive, std::string_view name,
                       const char *mode, uint64_t size, uint32_t time = 0)
{
    std::array<char, header_size + 1> text{};
    snprintf(
        text.data(), text.size(), "%-16.*s%-12u%-6d%-6d%-8s%-10" PRIu64 "`\n",
        static_cast<int>(name.size()), name.data(), time, 0, 0, mode, size);
    text_add(archive, {text.data(), header_size});
}

/* GNU's table, which is also Microsoft's first */
static void index_add(Archive &archive)
{
    uint64_t size = 4 * (uint64_t{archive.symbols.size()} + 1);
    for (const std::string_view name : archive.symbols)
        size += name.size() + 1;
    /* (as llvm-ar: GNU's table of names is never empty) */
    const bool is_filled =
        archive.symbols.empty() && archive.job.format == ArchiveFormat::Gnu;
    size += is_filled ? 3 : 0;
    header_add(archive, "/", "0", size + size % 2);
    big32_add(archive, archive.symbols.size());
    for (const Member &member : archive.members)
        for (uint32_t i = member.first_symbol; i < member.symbol_end; i++)
            big32_add(archive, member.offset);
    for (const std::string_view name : archive.symbols)
        name_add(archive, name);
    zeros_add(archive, (is_filled ? 3 : 0) + size % 2);
}

namespace
{
struct SortedSymbol {
    std::string_view name;
    uint32_t member = 0;
};
} // namespace

static bool is_before(const SortedSymbol &a, const SortedSymbol &b)
{
    return a.name < b.name;
}

/* Microsoft's second: by name */
static void sorted_index_add(Archive &archive)
{
    List<SortedSymbol> sorted;
    uint64_t size = 8 + 4 * uint64_t{archive.members.size()};
    for (uint32_t m = 0; m < archive.members.size(); m++) {
        const Member &member = archive.members[m];
        for (uint32_t i = member.first_symbol; i < member.symbol_end; i++) {
            sorted.push_back({.name = archive.symbols[i], .member = m});
            size += 2 + archive.symbols[i].size() + 1;
        }
    }
    std::sort(sorted.begin(), sorted.end(), is_before);
    header_add(archive, "/", "0", size + size % 2);
    little32_add(archive, archive.members.size());
    for (const Member &member : archive.members)
        little32_add(archive, member.offset);
    little32_add(archive, sorted.size());
    for (const SortedSymbol &symbol : sorted)
        little16_add(archive, symbol.member + 1);
    for (const SortedSymbol &symbol : sorted)
        name_add(archive, symbol.name);
    zeros_add(archive, size % 2);
}

/* a name in front of the member, which then begins at a multiple of 8 */
static uint64_t darwin_name_size(uint64_t offset, std::string_view name)
{
    const uint64_t before = offset + header_size;
    return common::align_up_power(before + name.size(), uint64_t{8}) - before;
}

static void darwin_header_add(Archive &archive, std::string_view name,
                              const char *mode, uint64_t size,
                              uint32_t time = 0)
{
    const uint64_t name_size = darwin_name_size(archive.bytes.size(), name);
    std::array<char, 24> text{};
    snprintf(text.data(), text.size(), "#1/%" PRIu64, name_size);
    header_add(archive, text.data(), mode, name_size + size, time);
    text_add(archive, name);
    zeros_add(archive, name_size - name.size());
}

static void darwin_index_add(Archive &archive)
{
    /* (as llvm-ar: with an object, the names are never empty) */
    const uint64_t filled =
        archive.has_object && archive.symbols.empty() ? 3 : 0;
    uint64_t names_size = filled;
    for (const std::string_view name : archive.symbols)
        names_size += name.size() + 1;
    const uint64_t size = 8 + 8 * uint64_t{archive.symbols.size()} + names_size;
    const uint64_t whole = common::align_up_power(size, uint64_t{8});
    darwin_header_add(archive, "__.SYMDEF", "0", whole);
    little32_add(archive, 8 * uint64_t{archive.symbols.size()});
    uint64_t name_offset = 0;
    for (const Member &member : archive.members)
        for (uint32_t i = member.first_symbol; i < member.symbol_end; i++) {
            little32_add(archive, name_offset);
            little32_add(archive, member.offset);
            name_offset += archive.symbols[i].size() + 1;
        }
    little32_add(archive, names_size);
    for (const std::string_view name : archive.symbols)
        name_add(archive, name);
    zeros_add(archive, whole - size + filled);
}

static void indexes_add(Archive &archive)
{
    text_add(archive, archive.job.thin ? "!<thin>\n" : "!<arch>\n");
    switch (archive.job.format) {
    case ArchiveFormat::Gnu:
        if (archive.has_object)
            index_add(archive);
        break;
    case ArchiveFormat::Darwin:
        darwin_index_add(archive);
        break;
    case ArchiveFormat::Microsoft:
        index_add(archive);
        sorted_index_add(archive);
        break;
    }
    if (archive.long_names.empty())
        return;
    std::array<char, header_size + 1> text{};
    snprintf(text.data(), text.size(), "%-48s%-10u`\n", "//",
             archive.long_names.size());
    text_add(archive, {text.data(), header_size});
    text_add(archive, {archive.long_names.data(), archive.long_names.size()});
}

/* gives each member its place, and the archive's whole size */
static uint64_t members_place(Archive &archive, uint64_t offset)
{
    for (Member &member : archive.members) {
        member.offset = offset;
        offset += header_size;
        if (archive.job.thin)
            continue;
        const uint64_t size = member.contents.size();
        if (archive.job.format == ArchiveFormat::Darwin)
            offset += darwin_name_size(member.offset, member.name) +
                      common::align_up_power(size, uint64_t{8});
        else
            offset += size + size % 2;
    }
    return offset;
}

static void members_add(Archive &archive)
{
    static constexpr const char *mode = "644";
    for (const Member &member : archive.members) {
        const uint64_t size = member.contents.size();
        uint64_t padding = size % 2;
        if (archive.job.format == ArchiveFormat::Darwin) {
            const uint64_t whole = common::align_up_power(size, uint64_t{8});
            padding = whole - size;
            darwin_header_add(archive, member.name, mode, whole, member.time);
        } else {
            std::array<char, 24> name{};
            if (is_long(archive, member))
                snprintf(name.data(), name.size(), "/%u", member.long_name);
            else
                snprintf(name.data(), name.size(), "%.*s/",
                         static_cast<int>(member.name.size()),
                         member.name.data());
            header_add(archive, name.data(), mode, size);
        }
        if (archive.job.thin)
            continue;
        text_add(archive, member.contents);
        for (uint64_t i = 0; i < padding; i++)
            archive.bytes.push_back('\n');
    }
}

/* ---- the run ---- */

/* Microsoft's tables name a symbol once: its first member has it */
static void repeated_drop(Archive &archive)
{
    common::Owned<common::unordered_set<common::StringKey>> met;
    uint32_t kept = 0;
    for (Member &member : archive.members) {
        const uint32_t first = kept;
        for (uint32_t i = member.first_symbol; i < member.symbol_end; i++) {
            const std::string_view name = archive.symbols[i];
            const auto key = common::string_key(
                name.data(), static_cast<uint32_t>(name.size()));
            if (met.contains(key))
                continue;
            met.insert(key);
            archive.symbols[kept++] = name;
        }
        member.first_symbol = first;
        member.symbol_end = kept;
    }
    archive.symbols.resize(kept);
}

static Status archive_make(Archive &archive, const StopFlag *stop)
{
    const ArchiveJob &job = archive.job;
    if (job.thin && job.format != ArchiveFormat::Gnu)
        return refuse(archive.result.diagnostics, Status::Failed, "archive",
                      {"only GNU's format has thin archives"});
    if (job.thin && job.output.empty())
        return refuse(archive.result.diagnostics, Status::Failed, "archive",
                      {"a thin archive needs a name: its members "
                       "are found from there"});
    for (const std::string_view path : job.members) {
        if (stop_requested(stop))
            return Status::Cancelled;
        if (const Status status = member_read(archive, path);
            status != Status::Ok)
            return status;
    }
    if (job.format == ArchiveFormat::Microsoft) {
        if (archive.members.size() > UINT16_MAX)
            return refuse(archive.result.diagnostics, Status::Failed, "archive",
                          {"too many members for this format"});
        repeated_drop(archive);
    }
    if (const Status status = names_make(archive); status != Status::Ok)
        return status;

    if (job.format == ArchiveFormat::Darwin)
        times_make(archive);

    /* once without the places, for the size of what is in front of them */
    indexes_add(archive);
    const uint64_t size = members_place(archive, archive.bytes.size());
    if (size > UINT32_MAX) /* (what the list of bytes can count) */
        return unimplemented(archive.result.diagnostics,
                             "an archive of 4 GiB or more");
    archive.bytes.clear();
    archive.bytes.reserve(static_cast<uint32_t>(size));
    indexes_add(archive);
    members_add(archive);
    return Status::Ok;
}

ArchiveResult archive_run(const ArchiveJob &job, const StopFlag *stop)
{
    ArchiveResult result;
    Archive archive(job, result);
    result.status = archive_make(archive, stop);
    if (result.status == Status::Ok) {
        if (job.output.empty()) {
            result.output = std::move(archive.bytes);
        } else {
            const OutputFile file = {.path = job.output,
                                     .contents = archive.bytes};
            result.status = output_files_write(
                job.place.directory, {&file, &file + 1}, result.diagnostics);
        }
    }
    result.dependencies = archive.files.dependencies_take();
    return result;
}

} // namespace vroom
