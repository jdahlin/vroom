/*
 * toolchain.h: the parts of a program that are not ours: the system's headers,
 * startup files and libraries, and where they are.
 *
 * Purpose: the one place that looks for an SDK, a GCC installation or a C
 * library.  Every front end and vbuild asks here.
 * Boundary: finding is separate from using.  toolchain_find reads directories
 * and compiles and links nothing; toolchain_link_inputs decides from what was
 * found and reads no file.  Neither reads an environment variable: a front end
 * puts what CPATH, SDKROOT or LIB says into the request.
 */
#ifndef VCC_VROOM_TOOLCHAIN_H
#define VCC_VROOM_TOOLCHAIN_H

#include <optional>
#include <stdint.h>
#include <string_view>

#include "common/span.h"
#include "common/vector.h"
#include "vroom/diagnostic.h"
#include "vroom/files.h"
#include "vroom/link.h"
#include "vroom/options.h"
#include "vroom/storage.h"

namespace vroom
{

enum class CxxLibrary : uint8_t { None, Libstdcxx, Libcxx, Microsoft };

/* What to look for.  Two equal requests in one session have one answer */
struct ToolchainRequest {
    Target target;
    std::string_view sysroot; /* empty: the target's usual place */
    /* where vroom's own headers and runtime are.  Said by whoever installed
       them, never guessed from the program's path */
    std::string_view resource_directory;
    /* empty: the system's own */
    std::optional<CxxLibrary> cxx_library;
    bool standard_includes = true;
    bool compiler_includes = true; /* <stddef.h> and its like, ours */
    bool cxx_standard_includes = true;
    bool startup_files = true;
    bool default_libraries = true;
    bool threads = false;
    bool wide_entry = false; /* Windows: the program starts at wmain */
    bool link_cxx_library = true;
    bool static_compiler_runtime = false;
    bool static_cxx_library = false;
};

/* What was found.  Owns its strings; not changed after toolchain_find made it,
   so any number of threads read it */
struct Toolchain {
    Storage storage;
    /* in search order, after the command's own */
    common::Owned<common::vector<IncludeDirectory>> include_directories;
    common::Owned<common::vector<std::string_view>> library_directories;
    std::string_view startup_directory;  /* crt1.o and its like */
    std::string_view compiler_directory; /* crtbegin.o, libgcc */
    std::string_view dynamic_linker;
    std::string_view resource_directory;
    /* what the lookup saw: installing a compiler changes the answer */
    Dependencies dependencies;
};

/* `toolchain` filled for `request` by what `files` shows, or a status and the diagnostics that say
   what is missing and where it was looked for */
[[nodiscard]] Status toolchain_find(const ToolchainRequest &request,
                                    Files &files, Toolchain &toolchain,
                                    Diagnostics &diagnostics);

/* What the target's linker is given around a program's own inputs, in order:
   startup files before them, libraries and end files behind */
struct ToolchainLinkInputs {
    common::Owned<common::vector<LinkInput>> before, after;
};
[[nodiscard]] Status toolchain_link_inputs(const ToolchainRequest &request,
                                           const Toolchain &toolchain,
                                           LinkOutput output,
                                           ToolchainLinkInputs &inputs,
                                           Diagnostics &diagnostics);

} // namespace vroom
#endif
