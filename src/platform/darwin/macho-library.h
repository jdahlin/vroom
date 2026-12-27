/* macho-library.h: the dynamic libraries a Mach-O link binds to: an SDK's .tbd
 * text stub or a dylib itself, with what it and the libraries it re-exports
 * export for arm64.  Read once a process and shared by its links, which run
 * concurrently: a library that has been returned does not change. */
#pragma once
#include "common/hash-table.h"
#include <algorithm>
#include <stdint.h>
#include <string_view>

namespace ld
{

/* TEXT's part from AT, at most LENGTH of it; empty past its end.  Not substr: it throws, which libstdc++ has out of
 * line and vlink is linked without */
inline std::string_view text_part(std::string_view text, size_t at,
                                  size_t length = std::string_view::npos)
{
    text.remove_prefix(std::min(at, text.size()));
    text.remove_suffix(text.size() - std::min(length, text.size()));
    return text;
}

struct MachoLibrary {
    const char *path = nullptr;    /* the file read */
    const char *install = nullptr; /* what dyld loads */
    uint32_t version = 0;          /* xxxx.yy.zz, as LC_LOAD_DYLIB has it */
    int64_t modified = 0;          /* the file's, in nanoseconds */
    common::unordered_set<common::StringKey> exports;
    /* of them, the weak definitions: every image uses the first one loaded */
    common::unordered_set<common::StringKey> weak_exports;
};

/* "1.2.3" as xxxx.yy.zz */
uint32_t macho_version_parse(const char *s);

/* the library at PATH, or the program there that a bundle is for; SDK: the root under which the ones it re-exports by
   path are.  Null: *WHY says what is wrong with the file */
const MachoLibrary *macho_library_open(const char *sdk, const char *path,
                                       const char **why);

/* the SDK's version from its SDKSettings.json; 0: there is none */
uint32_t macho_sdk_version_read(const char *sdk);

} // namespace ld
