/*
 * toolchain-mingw.cpp: Windows programs with MinGW-w64's C library.
 *
 * It comes in two shapes: with a GCC, as Debian, Fedora and MSYS2 have it, and
 * with clang's libraries, as LLVM-MinGW has.  The second has no libgcc: the
 * compiler's runtime library takes its place, and libunwind that of libgcc_s.
 */
#include "toolchain-gcc.h"
#include "toolchain-search.h"

namespace vroom
{

namespace
{

/* the directory of the target's own files, as every distribution calls it */
std::string_view target_name(const Target &target)
{
    return target.architecture == Architecture::A64 ? "/aarch64-w64-mingw32"
                                                    : "/x86_64-w64-mingw32";
}

void libstdcxx_add(const GccInstallation &gcc, Search &search)
{
    if (gcc.directory.empty())
        return;
    if (gcc.cxx_headers.empty()) {
        search.note(ToolchainPart::Libstdcxx, Verdict::Incomplete,
                    gcc.directory, "include/c++");
        return;
    }
    const std::string_view target = search.join({"/", gcc.triple});
    for (const std::string_view part :
         {std::string_view(), target, std::string_view("/backward")})
        search.headers(HeaderOwner::Libstdcxx, IncludeKind::System,
                       search.join({gcc.cxx_headers, part}),
                       search.join({gcc.cxx_headers_shown, part}));
}

/* in place of libgcc: vroom's own, or a clang's */
void compiler_runtime_find(const ToolchainRequest &request, Search &search,
                           Toolchain &found)
{
    for (const std::string_view directory : found.library_directories)
        if (search.exists(search.join({directory, "/libgcc.a"})))
            return;
    if (request.resource_directory.empty())
        return;
    const std::string_view architecture =
        request.target.architecture == Architecture::A64 ? "aarch64" : "x86_64";
    for (const std::string_view path :
         {search.join({"/lib/", architecture, "-w64-windows-gnu/libvccrt.a"}),
          search.join({"/lib/", architecture,
                       "-w64-windows-gnu/libclang_rt.builtins.a"}),
          search.join(
              {"/lib/windows/libclang_rt.builtins-", architecture, ".a"})})
        if (found.compiler_runtime.empty() &&
            search.look(ToolchainPart::CompilerRuntime,
                        search.join({request.resource_directory, path})))
            found.compiler_runtime =
                search.join({request.resource_directory, path});
}

} // namespace

void mingw_find(const ToolchainRequest &request, Search &search,
                Toolchain &found)
{
    /* (without a sysroot: a distribution's cross compiler) */
    const std::string_view base =
        search.below_sysroot({request.sysroot.empty() ? "/usr" : ""});
    const std::string_view target = target_name(request.target);
    std::string_view triple = target;
    triple.remove_prefix(1);
    const std::array roots = {search.join({base, "/lib/gcc"}),
                              search.join({base, "/lib64/gcc"})};
    const GccInstallation gcc =
        gcc_find(request, search, roots, {&triple, &triple + 1});
    found.compiler_directory = gcc.directory;

    libstdcxx_add(gcc, search);
    for (const std::string_view part : {target, std::string_view()})
        search.headers(HeaderOwner::Libcxx, IncludeKind::System,
                       search.join({base, part, "/include/c++/v1"}));
    search.compiler_headers(request.resource_directory);
    for (const std::string_view path :
         {search.join({base, target, "/include"}),
          search.join({base, target, "/usr/include"}),
          /* Fedora's */
          search.join({base, target, "/sys-root/mingw/include"})})
        search.headers(HeaderOwner::CLibrary, IncludeKind::System, path);
    /* the base's are the target's own but in a system that is not Windows */
    if (!request.sysroot.empty())
        search.headers(HeaderOwner::CLibrary, IncludeKind::System,
                       search.join({base, "/include"}));

    if (!gcc.directory.empty())
        search.libraries(gcc.directory);
    search.libraries(search.join({base, target, "/lib"}));
    search.libraries(search.join({base, target, "/mingw/lib"}));
    search.libraries(search.join({base, target, "/sys-root/mingw/lib"}));
    if (!request.sysroot.empty())
        search.libraries(search.join({base, "/lib"}));
    search.startup_files_find("crt2.o");
    if (found.compiler_directory.empty())
        found.compiler_directory = found.startup_directory;
    compiler_runtime_find(request, search, found);
}

static void compiler_runtime_add(const Toolchain &toolchain,
                                 const LinkOptions &link, const RuntimeUse &use,
                                 RuntimeList &list)
{
    /* C in a program, which is not unwound through, can do with the static
       one */
    const bool is_static =
        use.compiler_runtime_is_static ||
        link.kind == LinkOutput::StaticExecutable ||
        (!use.is_cxx && link.kind != LinkOutput::SharedLibrary);
    if (!toolchain.compiler_runtime.empty()) {
        list.end({}, toolchain.compiler_runtime);
        if (use.is_cxx)
            list.library("unwind");
    } else if (is_static) {
        list.library("gcc");
        list.library("gcc_eh");
    } else {
        list.library("gcc_s");
        list.library("gcc");
    }
}

/* the C library and what it needs of the compiler's */
static void c_library_add(const Toolchain &toolchain, const LinkOptions &link,
                          const RuntimeUse &use, RuntimeList &list)
{
    list.library("mingw32");
    compiler_runtime_add(toolchain, link, use, list);
    list.library("moldname");
    list.library("mingwex");
    list.library("msvcrt");
}

void mingw_runtime(const Toolchain &toolchain, const LinkOptions &link,
                   const RuntimeUse &use, CxxLibrary library,
                   RuntimeInputs &inputs, RuntimeList &list)
{
    const bool is_static = link.kind == LinkOutput::StaticExecutable;
    if (link.kind == LinkOutput::SharedLibrary)
        inputs.entry = "DllMainCRTStartup";
    if (use.startup_files) {
        std::string_view first = use.wide_entry ? "crt2u.o" : "crt2.o";
        if (link.kind == LinkOutput::SharedLibrary)
            first = "dllcrt2.o";
        list.start(toolchain.startup_directory, first);
        list.start(toolchain.compiler_directory, "crtbegin.o");
    }
    if (use.default_libraries) {
        list.cxx_library(use, library, is_static);
        if (is_static)
            list.state(LinkInputKind::GroupBegin);
        c_library_add(toolchain, link, use, list);
        if (use.threads)
            list.library("pthread");
        const auto *format = std::get_if<PeLinkOptions>(&link.format);
        if (format && format->console == false) {
            list.library("gdi32");
            list.library("comdlg32");
        }
        for (const std::string_view name :
             {"advapi32", "shell32", "user32", "kernel32"})
            list.library(name);
        /* libraries that need each other are read again */
        if (is_static) {
            list.state(LinkInputKind::GroupEnd);
        } else {
            c_library_add(toolchain, link, use, list);
            list.library("kernel32");
        }
    }
    if (use.startup_files)
        list.end(toolchain.compiler_directory, "crtend.o");
}

} // namespace vroom
