/*
 * path-prefix.h: paths that are shown with another start (-ffile-prefix-map).
 *
 * Purpose: the one rule for __FILE__ and for debug information: of several
 * prefixes the last that fits holds, and it is text, not a directory's name.
 */
#ifndef VCC_COMMON_PATH_PREFIX_H
#define VCC_COMMON_PATH_PREFIX_H

#include <string_view>

#include "common/span.h"

namespace common
{

struct PathPrefix {
    std::string_view from, to;
};

/* `path` is start, then rest */
struct ShownPath {
    std::string_view start, rest;
};

constexpr ShownPath path_shown(VspanRange<const PathPrefix> prefixes,
                               std::string_view path)
{
    for (size_t i = prefixes.size(); i-- > 0;) {
        const PathPrefix &prefix = prefixes[i];
        if (path.starts_with(prefix.from)) {
            path.remove_prefix(prefix.from.size());
            return {.start = prefix.to, .rest = path};
        }
    }
    return {.start = {}, .rest = path};
}

} // namespace common
#endif
