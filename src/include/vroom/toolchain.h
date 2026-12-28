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
#include "vroom/options.h"
#include "vroom/storage.h"

namespace vroom
{

struct LinkInput; /* vroom/invocation.h */
enum class LinkOutput : uint8_t;

enum class CxxLibrary : uint8_t { None, Libstdcxx, Libcxx, Microsoft };

/* What to look for.  Two equal requests in one session have one answer */
struct ToolchainRequest {
    Target target;
    std::string_view sysroot; /* empty: the target's usual place */
    /* empty: the system's own */
    std::optional<CxxLibrary> cxx_library;
    bool standard_includes = true;
    bool cxx_standard_includes = true;
    bool startup_files = true;
    bool default_libraries = true;
    bool threads = false;
    bool static_compiler_runtime = false;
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
};

/* `toolchain` filled for `request`, or a status and the diagnostics that say
   what is missing and where it was looked for */
[[nodiscard]] Status toolchain_find(const ToolchainRequest &request,
                                    Toolchain &toolchain,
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
