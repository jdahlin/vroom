/* macho-library.h: the dynamic libraries a Mach-O link binds to: an SDK's .tbd
 * text stub or a dylib itself, with what it and the libraries it re-exports
 * export for arm64.  Read once a process and shared by its links, which run
 * concurrently: a library that has been returned does not change. */
#pragma once
#include "common/hash-table.h"
#include <stdint.h>

namespace ld
{

struct MachoLibrary {
    const char *path = nullptr;    /* the file read */
    const char *install = nullptr; /* what dyld loads */
    uint32_t version = 0;          /* xxxx.yy.zz, as LC_LOAD_DYLIB has it */
    common::unordered_set<common::StringKey> exports;
};

/* "1.2.3" as xxxx.yy.zz */
uint32_t macho_version_parse(const char *s);

/* the library at PATH; SDK: the root under which the ones it re-exports by
   path are.  Null: *WHY says what is wrong with the file */
const MachoLibrary *macho_library_open(const char *sdk, const char *path,
                                       const char **why);

/* the SDK's version from its SDKSettings.json; 0: there is none */
uint32_t macho_sdk_version_read(const char *sdk);

} // namespace ld
