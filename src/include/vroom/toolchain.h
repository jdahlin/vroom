/*
 * toolchain.h: the parts of a program that are not ours: the system's headers,
 * startup files and libraries, and where they are.
 *
 * Purpose: the one place that looks for an SDK, a GCC installation or a C
 * library.  Every front end and vbuild asks here.  Three questions, apart:
 *   toolchain_find      what is installed for a target; once in a session
 *   toolchain_headers   which directories one source searches
 *   toolchain_runtime   what one link gets around its own inputs
 * Boundary: only the first reads the disk, and it compiles and links nothing.
 * None reads an environment variable: a front end puts what SDKROOT, INCLUDE or
 * LIB says into the request.
 */
#ifndef VCC_VROOM_TOOLCHAIN_H
#define VCC_VROOM_TOOLCHAIN_H

#include <array>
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

/* What Windows says of where things are, which no file has.  A caller that is
   not on Windows leaves it empty, or names what it has copied there */
struct WindowsPlaces {
    /* Visual Studio's own directories: the one with VC/ in it */
    common::VspanRange<const std::string_view> visual_studios;
    /* where programs are installed; looked through after the ones above */
    common::VspanRange<const std::string_view> program_files;
    std::string_view kits; /* ".../Windows Kits/10" */
    /* INCLUDE's and LIB's, as a developer prompt sets them.  One that is not
       empty is used as it is, in place of what would be found */
    common::VspanRange<const std::string_view> include_directories;
    common::VspanRange<const std::string_view> library_directories;
};

/* The registry's answer: visual_studios and kits; empty where there is none */
[[nodiscard]] WindowsPlaces windows_places_find(Storage &storage);

/* Where to look.  Nothing about what a command uses: requests that are equal
   have one answer in a session */
struct ToolchainRequest {
    Target target;
    std::string_view sysroot; /* empty: the target's usual place */
    /* where vroom's own headers and runtime are.  Said by whoever installed
       them, never guessed from the program's path */
    std::string_view resource_directory;
    /* vroom's own C++ library (src/headers/cxx).  A build tree has it in another
       place than the directory above, which is a clang's there */
    std::string_view cxx_directory;
    std::string_view cxx_runtime;   /* ... and its archive, libv++.a */
    std::string_view gcc_directory; /* this GCC; empty: the newest */
    /* what GCC was installed in: DIR of DIR/lib/gcc/TRIPLE/VERSION, whose
       newest is taken; empty: the system's */
    std::string_view gcc_root;
    /* where startup files are looked for before the system's places (-B) */
    common::VspanRange<const std::string_view> prefixes;
    /* a macOS SDK to use without a sysroot, if there is such a directory */
    std::string_view sdk_directory;
    WindowsPlaces windows;
};

enum class ToolchainPart : uint8_t {
    CompilerHeaders,
    CompilerRuntime,
    CLibraryHeaders,
    Libstdcxx,
    Libcxx,
    VroomCxx,
    StartupFiles,
    Gcc,
    MacosSdk,
    VisualStudio,
    WindowsSdk
};

/* A place that was looked at, and what came of it.  -v and the errors are made
   of these, so they cannot say anything else than what was done */
enum class Verdict : uint8_t { Used, Older, Incomplete, Absent };
struct Candidate {
    ToolchainPart part = ToolchainPart::CompilerHeaders;
    Verdict verdict = Verdict::Absent;
    std::string_view path;
    std::string_view lacks; /* of Incomplete: "crtbegin.o" */
};

/* Whose a header directory is, so that a source can do without */
enum class HeaderOwner : uint8_t {
    Compiler,
    CLibrary,
    Libstdcxx,
    Libcxx,
    VroomCxx
};
struct SystemDirectory {
    HeaderOwner owner = HeaderOwner::Compiler;
    IncludeDirectory directory;
};

/* a startup file that is not where the others are */
struct StartupFile {
    std::string_view name; /* "crt1.o" */
    std::string_view path;
};

enum class CxxLibrary : uint8_t { Libstdcxx, Libcxx, Microsoft, Vroom };
[[nodiscard]] CxxLibrary cxx_library_default(const Target &target);

/* What is installed, whether or not a command uses it.  A part that is not
   there is empty, and `candidates` has where it was looked for.  Owns its
   strings; not changed once made, so any number of threads read it */
struct Toolchain {
    Storage storage;
    /* the request's, without the processor's name and features */
    Target target;
    std::string_view sysroot; /* the request's, or the SDK that was found */
    /* all of them, in search order.  Leaving out what a source does not use
       gives its order too */
    common::Owned<common::vector<SystemDirectory>> headers;
    common::Owned<common::vector<std::string_view>> library_directories;
    std::string_view startup_directory; /* crt1.o and its like */
    /* the request's prefixes, and what is there in place of the system's */
    common::VspanRange<const std::string_view> prefixes;
    common::Owned<common::vector<StartupFile>> startup_files;
    /* WebAssembly's, where they have names of their own; else empty */
    std::string_view command_start, reactor_start;
    std::string_view compiler_directory; /* crtbegin.o, libgcc */
    std::string_view compiler_runtime;   /* a library in place of libgcc */
    std::string_view cxx_runtime;        /* of vroom's own C++ library */
    std::string_view dynamic_linker;     /* its path when the program runs */
    /* a file that describes the SDK.  clang reads it, so its depfiles name it
       first */
    std::string_view sdk_settings;
    common::Owned<common::vector<Candidate>> candidates;
    Dependencies dependencies;
    /* what toolchain_headers answers when a source does without nothing, by
       CxxLibrary; the last: for C.  Made once, since most sources get these */
    std::array<common::VspanRange<const IncludeDirectory>, 5> usual_headers;
};

/* What `files` shows for `request`.  Fails only when the target is one we do
   not know: a part that is not installed is no failure until it is used */
[[nodiscard]] Result<Toolchain> toolchain_find(const ToolchainRequest &request,
                                               Files &files);

/* The directories one source searches behind the command's own, in order.  They
   are the toolchain's, or a list in `storage` that points into it.  For C,
   use.cxx_library is false whatever the command says.  Cannot fail: a source
   that includes nothing needs none */
[[nodiscard]] common::VspanRange<const IncludeDirectory>
toolchain_headers(const Toolchain &toolchain, const HeaderUse &use,
                  CxxLibrary library, Storage &storage);

/* Why a header may not be found, for the note under that error: the first part
   that `use` and `library` want and that is not installed.  Empty: they are all
   there, so the header is of something else */
[[nodiscard]] std::string_view
toolchain_headers_missing(const Toolchain &toolchain, const HeaderUse &use,
                          CxxLibrary library, Storage &storage);

/* What the target's linker is given around a program's own inputs, in order:
   startup files before them, libraries and end files behind */
struct RuntimeInputs {
    common::Owned<common::vector<LinkInput>> before, after;
    std::string_view entry; /* empty: the format's usual */
};
/* Fails when a part that the link uses is not installed.  Strings that are not
   the toolchain's are in `storage` */
[[nodiscard]] Result<RuntimeInputs>
toolchain_runtime(const Toolchain &toolchain, const LinkOptions &link,
                  const RuntimeUse &use, CxxLibrary library, Storage &storage);

/* "no GCC installation was found; looked in ..."; empty: the part is there, or
   was not looked for */
[[nodiscard]] std::string_view toolchain_missing(const Toolchain &toolchain,
                                                 ToolchainPart part,
                                                 Storage &storage);

} // namespace vroom
#endif
