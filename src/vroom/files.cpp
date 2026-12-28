/* files.cpp: reading files, and remembering which (vroom/files.h). */
#include "vroom/files.h"

#include <algorithm>
#include <errno.h>
#include <string.h>

#include "common/buffer.h"
#include "common/digest.h"
#include "port/fd.h"
#include "port/path.h"

namespace vroom
{

Files::~Files()
{
    for (port::FileMapping &mapping : mapped)
        port::file_unmap(&mapping);
}

/* `path` as the host's calls take it: whole, and with a NUL after it.  Valid
   until the next one */
const char *Files::disk_path(std::string_view path)
{
    path_text.clear();
    const bool is_relative =
        path.empty() || !(port::path_is_separator(path[0]) ||
                          (path.size() > 1 && path[1] == ':'));
    if (is_relative && !source.directory.empty()) {
        path_text.append_range(source.directory);
        path_text.push_back('/');
    }
    path_text.append_range(path);
    path_text.push_back(0);
    return path_text.begin();
}

std::optional<std::string_view>
Files::read(std::string_view path, Status &status, Diagnostics &diagnostics)
{
    for (uint32_t i = 0; i < seen.read.size(); i++)
        if (seen.read[i].path == path)
            return contents[i];
    std::optional<std::string_view> content;
    for (const GivenFile &file : source.given)
        if (!content && file.path == path)
            content = file.content;
    if (!content && source.disk) {
        port::FileMapping mapping = {};
        port::FileStat information{};
        if (port::file_map(disk_path(path), &mapping, &information)) {
            mapped.push_back(mapping);
            const void *bytes = mapping.p;
            content = {static_cast<const char *>(bytes), mapping.n};
        } else if (errno != ENOENT && errno != ENOTDIR) {
            diagnostics.add({.severity = Severity::Error,
                             .id = "file-unreadable",
                             .message = strerror(errno),
                             .location = {.path = path}});
            status = Status::SystemFailed;
            return std::nullopt;
        }
    }
    if (!content) {
        seen.absent.push_back(seen.storage.text_copy(path));
        return std::nullopt;
    }
    seen.read.push_back(
        {.path = seen.storage.text_copy(path),
         .digest = common::digest_xxh3(content->data(), content->size())});
    contents.push_back(*content);
    return content;
}

/* what of `path` lies below `directory`; empty: nothing does */
static std::string_view path_below(std::string_view path,
                                   std::string_view directory)
{
    while (directory.ends_with('/'))
        directory.remove_suffix(1);
    if (!path.starts_with(directory))
        return {};
    path.remove_prefix(directory.size());
    if (!path.starts_with('/'))
        return {};
    path.remove_prefix(1);
    return path;
}

bool Files::exists(std::string_view path)
{
    bool found = false;
    for (const GivenFile &file : source.given)
        found =
            found || file.path == path || !path_below(file.path, path).empty();
    if (!found && source.disk)
        found = !port::path_access(disk_path(path), port::ACCESS_EXISTS);
    auto &list = found ? seen.present : seen.absent;
    list.push_back(seen.storage.text_copy(path));
    return found;
}

static bool is_before(std::string_view a, std::string_view b)
{
    return a < b;
}

common::VspanRange<const std::string_view>
Files::names(std::string_view directory)
{
    common::Owned<common::vector<std::string_view>> found;
    for (const GivenFile &file : source.given) {
        const std::string_view below = path_below(file.path, directory);
        if (!below.empty())
            found.push_back(
                {below.data(), std::min(below.find('/'), below.size())});
    }
    if (source.disk) {
        port::DirList list(disk_path(directory));
        while (const char *name = list.next())
            if (strcmp(name, ".") != 0 && strcmp(name, "..") != 0)
                found.push_back(seen.storage.text_copy(name));
    }
    std::sort(found.begin(), found.end(), is_before);
    uint32_t kept = 0;
    common::Buffer text = {}; /* the names, each with a NUL behind it */
    for (const std::string_view name : found) {
        if (kept && found[kept - 1] == name)
            continue;
        found[kept++] = name;
        common::buffer_append(&text, name.data(), name.size());
        common::buffer_append(&text, "", 1);
    }
    found.resize(kept);
    seen.listed.push_back({.path = seen.storage.text_copy(directory),
                           .digest = common::digest_xxh3(text.p, text.n)});
    common::buffer_release(&text);
    return seen.storage.array_copy<std::string_view>(found);
}

} // namespace vroom
