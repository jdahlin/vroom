/*
 * path.h: questions about the text of a path.
 *
 * Purpose: a path in a request may be of any host, and is no C string.
 * Boundary: text alone; asks no file system.
 */
#ifndef VCC_VROOM_PATH_H
#define VCC_VROOM_PATH_H

#include <string_view>

#include "port/fd.h"
#include "port/file.h"
#include "port/path.h"
#include "vroom/storage.h"

namespace vroom
{

/* whether it means the same file in every directory: "/x", "C:/x", and the
   device NUL, which is in none */
inline bool path_is_whole(std::string_view path)
{
    return !path.empty() &&
           (port::path_is_separator(path[0]) ||
            (path.size() > 1 && path[1] == ':') || path == port::NULL_DEVICE);
}

/* `path` of a job in `directory` as the host's calls take it: whole, with a NUL
   after it.  An empty directory: the process's */
inline const char *path_in(std::string_view directory, std::string_view path,
                           Storage &storage)
{
    if (directory.empty() || path_is_whole(path))
        return storage.text_copy(path).data();
    return storage.text_join({directory, "/", path}).data();
}

} // namespace vroom
#endif
