#ifndef VCC_FRONTEND_CPLUSPLUS_MODULE_FILE_H
#define VCC_FRONTEND_CPLUSPLUS_MODULE_FILE_H
/*
 * module-file.h: vcc's module file (.pcm), what a C++20 module unit leaves
 * for the translation units that import it (doc/PLAN-modules.md):
 *
 *     VCCPCM 1
 *     language 20 0
 *     module M:part
 *     text 1234
 *     ... the unit after phase 4, as -E prints it, 1234 bytes
 */
#include "common/buffer.h"
#include "frontend/cplusplus/optional.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cplusplus
{

/* what an importing translation unit must have the same */
struct ModuleFileOptions {
    int edition; /* 20, 23, 26 */
    bool gnu;
};

struct ModuleFile {
    ModuleFileOptions options;
    std::string_view name; /* with its partition, M:part */
    std::string_view text;
};

/* `text` is a unit's -E output; false: it declares no module that another
   unit can import (no module-declaration, or an implementation unit's).
   `precompiled`: the text begins with a precompiled header's declarations,
   and has them in the global module fragment in the file */
bool module_file_make(const ModuleFileOptions &options, std::string_view text,
                      bool precompiled, common::Buffer &file);

enum class ModuleLineKind : uint8_t { Module, Import };

/* a module- or import-declaration in a unit's -E output */
struct ModuleLine {
    ModuleLineKind kind;
    bool exported;
};

/* the next one that names a module, taken off `text` with all before it; its
   name, without white space, replaces `name` (`:part`: a partition's alone).
   Not `module;`, `module :private;` nor a header unit's import */
bool module_line_next(std::string_view &text, ModuleLine &line,
                      common::Buffer &name);

/* the views are into `file`; none: not a module file, or a truncated one */
Optional<ModuleFile> module_file_read(std::string_view file);

} // namespace cplusplus

#endif
