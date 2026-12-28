/*
 * files.cpp: reading files, and remembering which (vroom/files.h).
 * Given files are written; the disk is a stub.
 */
#include "vroom/files.h"

#include "common/digest.h"

namespace vroom
{

std::optional<std::string_view>
Files::read(std::string_view path, Status &status, Diagnostics &diagnostics)
{
    for (const GivenFile &file : given_files) {
        if (file.path != path)
            continue;
        for (const FileRead &before : seen.read)
            if (before.path == path)
                return file.content;
        seen.read.push_back({.path = seen.storage.text_copy(path),
                             .digest = common::digest_xxh3(
                                 file.content.data(), file.content.size())});
        return file.content;
    }
    status = unimplemented(diagnostics, "reading a file from disk");
    return std::nullopt;
}

} // namespace vroom
