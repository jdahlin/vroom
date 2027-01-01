/*
 * toolchain-linux.cpp: where Linux distributions put a toolchain's parts, and
 * what a program links there.
 *
 * The order of the directories is clang's, but for those that are not there,
 * which are left out.  What a distribution does its own way is an entry in the
 * tables here, not code.
 */
#include <array>

#include "toolchain-gcc.h"
#include "toolchain-search.h"

namespace vroom
{

namespace
{

/* what differs from processor to processor, and between C libraries */
struct LinuxLayout {
    Architecture architecture;
    CLibrary c_library;
    /* Debian's directories for one of several systems have this name */
    std::string_view multiarch;
    std::string_view dynamic_linker;
    /* the names GCC goes by: Debian's, Arch's, Fedora's, SUSE's, Amazon's */
    std::array<std::string_view, 7> gcc_triples;
};

constexpr std::array layouts = {
    LinuxLayout{.architecture = Architecture::X64,
                .c_library = CLibrary::Gnu,
                .multiarch = "x86_64-linux-gnu",
                .dynamic_linker = "/lib64/ld-linux-x86-64.so.2",
                .gcc_triples = {"x86_64-linux-gnu", "x86_64-pc-linux-gnu",
                                "x86_64-redhat-linux", "x86_64-suse-linux",
                                "x86_64-unknown-linux-gnu",
                                "x86_64-amazon-linux",
                                "x86_64-slackware-linux"}},
    LinuxLayout{
        .architecture = Architecture::A64,
        .c_library = CLibrary::Gnu,
        .multiarch = "aarch64-linux-gnu",
        .dynamic_linker = "/lib/ld-linux-aarch64.so.1",
        .gcc_triples = {"aarch64-linux-gnu", "aarch64-unknown-linux-gnu",
                        "aarch64-redhat-linux", "aarch64-suse-linux",
                        "aarch64-none-linux-gnu", "aarch64-amazon-linux",
                        "aarch64-slackware-linux"}},
    LinuxLayout{.architecture = Architecture::X64,
                .c_library = CLibrary::Musl,
                .multiarch = "x86_64-linux-musl",
                .dynamic_linker = "/lib/ld-musl-x86_64.so.1",
                .gcc_triples = {"x86_64-alpine-linux-musl",
                                "x86_64-unknown-linux-musl",
                                "x86_64-linux-musl"}},
    LinuxLayout{.architecture = Architecture::A64,
                .c_library = CLibrary::Musl,
                .multiarch = "aarch64-linux-musl",
                .dynamic_linker = "/lib/ld-musl-aarch64.so.1",
                .gcc_triples = {"aarch64-alpine-linux-musl",
                                "aarch64-unknown-linux-musl",
                                "aarch64-linux-musl"}}};

const LinuxLayout *layout_of(const Target &target)
{
    for (const LinuxLayout &layout : layouts)
        if (layout.architecture == target.architecture &&
            layout.c_library == target.c_library)
            return &layout;
    return nullptr;
}

/* false: there is none, which is not worth a note */
bool cxx_directory_add(Search &search, std::string_view path,
                       std::string_view shown)
{
    return search.exists(path) &&
           search.headers(HeaderOwner::Libstdcxx, IncludeKind::System, path,
                          shown);
}

void libstdcxx_add(const GccInstallation &gcc, const LinuxLayout &layout,
                   Search &search)
{
    if (gcc.cxx_headers.empty()) {
        if (!gcc.directory.empty())
            search.note(ToolchainPart::Libstdcxx, Verdict::Incomplete,
                        gcc.directory, "include/c++");
        return;
    }
    cxx_directory_add(search, gcc.cxx_headers, gcc.cxx_headers_shown);
    /* the target's own: Debian has them elsewhere */
    if (!cxx_directory_add(
            search, search.join({gcc.cxx_headers, "/", gcc.triple}),
            search.join({gcc.cxx_headers_shown, "/", gcc.triple})))
        cxx_directory_add(
            search,
            search.below_sysroot(
                {"/usr/include/", layout.multiarch, "/c++/", gcc.version}),
            search.join({gcc.directory, "/../../../../include/",
                         layout.multiarch, "/c++/", gcc.version}));
    cxx_directory_add(search, search.join({gcc.cxx_headers, "/backward"}),
                      search.join({gcc.cxx_headers_shown, "/backward"}));
}

void c_directory_add(Search &search, IncludeKind kind, std::string_view path)
{
    search.headers(HeaderOwner::CLibrary, kind, search.below_sysroot({path}));
}

void c_headers_add(const GccInstallation &gcc, const LinuxLayout &layout,
                   Search &search)
{
    c_directory_add(search, IncludeKind::System, "/usr/local/include");
    if (!gcc.directory.empty())
        search.headers(HeaderOwner::CLibrary, IncludeKind::System,
                       search.below_sysroot({"/usr/", gcc.triple, "/include"}),
                       search.join({gcc.directory, "/../../../../", gcc.triple,
                                    "/include"}));
    c_directory_add(search, IncludeKind::SystemC,
                    search.join({"/usr/include/", layout.multiarch}));
    c_directory_add(search, IncludeKind::SystemC, "/include");
    c_directory_add(search, IncludeKind::SystemC, "/usr/include");
}

void libraries_add(const GccInstallation &gcc, const LinuxLayout &layout,
                   Search &search)
{
    if (!gcc.directory.empty()) {
        search.libraries(gcc.directory);
        const std::string_view up =
            search.join({gcc.directory, "/../../../.."});
        search.libraries(search.below_sysroot({"/usr/", gcc.triple, "/lib"}),
                         search.join({up, "/", gcc.triple, "/lib"}));
        search.libraries(search.below_sysroot({"/usr/lib64"}),
                         search.join({up, "/lib64"}));
    }
    search.libraries(search.below_sysroot({"/lib/", layout.multiarch}));
    search.libraries(search.below_sysroot({"/lib64"}),
                     search.below_sysroot({"/lib/../lib64"}));
    search.libraries(search.below_sysroot({"/usr/lib/", layout.multiarch}));
    search.libraries(search.below_sysroot({"/usr/lib64"}));
    search.libraries(search.below_sysroot({"/lib"}));
    search.libraries(search.below_sysroot({"/usr/lib"}));
}

} // namespace

void linux_find(const ToolchainRequest &request, Search &search,
                Toolchain &found)
{
    const LinuxLayout *layout = layout_of(request.target);
    if (!layout) {
        search.compiler_headers(request.resource_directory);
        return;
    }
    const std::string_view above = request.gcc_root.empty()
                                       ? search.below_sysroot({"/usr"})
                                       : request.gcc_root;
    const std::array roots = {search.join({above, "/lib64/gcc"}),
                              search.join({above, "/lib/gcc"}),
                              search.join({above, "/lib/gcc-cross"})};
    const GccInstallation gcc =
        gcc_find(request, search, roots, layout->gcc_triples);
    found.compiler_directory = gcc.directory;
    found.dynamic_linker = layout->dynamic_linker;

    libstdcxx_add(gcc, *layout, search);
    for (const std::string_view path :
         {"/usr/local/include/c++/v1", "/usr/include/c++/v1"})
        if (search.headers(HeaderOwner::Libcxx, IncludeKind::System,
                           search.below_sysroot({path})))
            break;
    if (!request.cxx_directory.empty())
        search.headers(HeaderOwner::VroomCxx, IncludeKind::System,
                       request.cxx_directory);
    if (!request.cxx_runtime.empty() && search.exists(request.cxx_runtime))
        found.cxx_runtime = found.storage.text_copy(request.cxx_runtime);
    /* musl has <stddef.h> and its like itself, and means its own */
    const bool own_last = layout->c_library == CLibrary::Musl;
    if (!own_last)
        search.compiler_headers(request.resource_directory);
    c_headers_add(gcc, *layout, search);
    if (own_last)
        search.compiler_headers(request.resource_directory);
    libraries_add(gcc, *layout, search);
    search.startup_files_find("crt1.o");
}

/* libgcc: one part is always static; the other unwinds the stack */
static void compiler_runtime_add(const RuntimeUse &use, RuntimeList &list)
{
    if (use.compiler_runtime_is_static) {
        list.library("gcc");
        list.library("gcc_eh");
    } else if (use.is_cxx) {
        list.library("gcc_s");
        list.library("gcc");
    } else { /* C seldom unwinds */
        list.library("gcc");
        list.state(LinkInputKind::AsNeededOn);
        list.library("gcc_s");
        list.state(LinkInputKind::AsNeededOff);
    }
}

void linux_runtime(const Toolchain &toolchain, const LinkOptions &link,
                   const RuntimeUse &use, CxxLibrary library, RuntimeList &list)
{
    const std::string_view libc = toolchain.startup_directory;
    const std::string_view gcc = toolchain.compiler_directory;
    const bool is_static =
        link.kind == LinkOutput::StaticExecutable ||
        link.kind == LinkOutput::StaticPositionIndependentExecutable;
    /* code that can be loaded anywhere has begin and end files of its own */
    bool moves = true;
    std::string_view first, begin = "crtbeginS.o";
    switch (link.kind) {
    case LinkOutput::Executable:
        first = "crt1.o";
        begin = "crtbegin.o";
        moves = false;
        break;
    case LinkOutput::StaticExecutable:
        first = "crt1.o";
        begin = "crtbeginT.o";
        moves = false;
        break;
    case LinkOutput::PositionIndependentExecutable:
        first = "Scrt1.o";
        break;
    case LinkOutput::StaticPositionIndependentExecutable:
        first = "rcrt1.o";
        break;
    case LinkOutput::SharedLibrary:
    case LinkOutput::Relocatable:
        break;
    }
    if (use.startup_files) {
        if (!first.empty())
            list.start(libc, first);
        list.start(libc, "crti.o");
        list.start(gcc, begin);
    }
    if (use.default_libraries) {
        if (use.is_cxx && use.cxx_library && library == CxxLibrary::Vroom &&
            !toolchain.cxx_runtime.empty())
            list.end({}, toolchain.cxx_runtime);
        list.cxx_library(use, library, is_static);
        if (use.is_cxx)
            list.library("m");
        if (is_static) {
            list.state(LinkInputKind::GroupBegin);
            list.library("gcc");
            list.library("gcc_eh");
        } else {
            compiler_runtime_add(use, list);
        }
        if (use.threads)
            list.library("pthread");
        list.library("c");
        if (is_static)
            list.state(LinkInputKind::GroupEnd);
        else
            compiler_runtime_add(use, list);
    }
    if (use.startup_files) {
        list.end(gcc, moves ? "crtendS.o" : "crtend.o");
        list.end(libc, "crtn.o");
    }
}

} // namespace vroom
