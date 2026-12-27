/* macho-exports.h: the exports trie of a Mach-O image (LC_DYLD_EXPORTS_TRIE), where dyld looks up the
 * names that other images and dlsym ask for. */
#pragma once
#include "common/buffer.h"
#include "common/vector.h"
#include <stdint.h>

namespace ld
{

/* EXPORT_SYMBOL_FLAGS_* of <mach-o/loader.h> */
inline constexpr uint32_t ExportThreadLocal = 1;
inline constexpr uint32_t ExportAbsolute = 2;
inline constexpr uint32_t ExportWeakDefinition = 4;

struct MachoExport {
    const char *name;
    uint64_t address; /* from the image's base; an absolute symbol's value */
    uint32_t flags;
};

/* appends the trie of EXPORTS, which are in the order of their names (strcmp's), each once */
void exports_trie_append(common::Buffer *out,
                         const common::vector<MachoExport> &exports);

} // namespace ld
