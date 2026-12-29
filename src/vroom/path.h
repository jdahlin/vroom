/*
 * path.h: questions about the text of a path.
 *
 * Purpose: a path in a request may be of any host, and is no C string.
 * Boundary: text alone; asks no file system.
 */
#ifndef VCC_VROOM_PATH_H
#define VCC_VROOM_PATH_H

#include <string_view>

namespace vroom
{

/* whether it means the same file in every directory: "/x", "C:/x" */
inline bool path_is_whole(std::string_view path)
{
    return path.starts_with('/') || (path.size() > 1 && path[1] == ':');
}

} // namespace vroom
#endif
