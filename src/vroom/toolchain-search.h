/*
 * toolchain-search.h: looking for a toolchain's parts, and noting where.
 *
 * Purpose: what the finders of all systems do: a path below the sysroot, a
 * directory that may be there, the newest of several versions.  Each place that
 * is looked at becomes a Candidate here, so no finder can forget to say so.
 * Boundary: knows no system's layout; that is its caller's.
 */
#ifndef VCC_VROOM_TOOLCHAIN_SEARCH_H
#define VCC_VROOM_TOOLCHAIN_SEARCH_H

#include <array>
#include <initializer_list>
#include <stdint.h>
#include <string_view>

#include "vroom/toolchain.h"

namespace vroom
{

/* "14.2.1" or "13-posix": how versions are named and ordered */
struct Version {
    std::array<uint32_t, 4> numbers = {};
    std::string_view suffix; /* "-posix"; older than the same without one */
};
/* false: the name is no version */
[[nodiscard]] bool version_parse(std::string_view name, Version &version);
[[nodiscard]] bool version_is_newer(const Version &a, const Version &b);

class Search
{
  public:
    Search(Files &from, Toolchain &to) : files(from), found(to)
    {
    }

    /* the parts behind the sysroot, as one path */
    std::string_view
    below_sysroot(std::initializer_list<std::string_view> parts);
    std::string_view join(std::initializer_list<std::string_view> parts)
    {
        return found.storage.text_join(parts);
    }

    /* asks, and notes nothing */
    bool exists(std::string_view path)
    {
        return files.exists(path);
    }
    common::VspanRange<const std::string_view> names(std::string_view directory)
    {
        return files.names(directory);
    }

    void note(ToolchainPart part, Verdict verdict, std::string_view path,
              std::string_view lacks = {})
    {
        found.candidates.push_back(
            {.part = part, .verdict = verdict, .path = path, .lacks = lacks});
    }
    /* whether it is there; noted either way */
    bool look(ToolchainPart part, std::string_view path);

    /* a header directory, if it is there; false: it is not */
    bool headers(HeaderOwner owner, IncludeKind kind, std::string_view path)
    {
        return headers(owner, kind, path, path);
    }
    /* ... that is looked for as `path` and shown as `shown`, as clang does */
    bool headers(HeaderOwner owner, IncludeKind kind, std::string_view path,
                 std::string_view shown);
    /* vroom's, from the resource directory */
    void compiler_headers(std::string_view resource_directory);

    /* where -lNAME is looked for, if it is there */
    bool libraries(std::string_view path)
    {
        return libraries(path, path);
    }
    bool libraries(std::string_view path, std::string_view shown);
    /* the first of the library directories that has the file `name` is where the
       startup files are */
    void startup_files_find(std::string_view name);

  private:
    bool own_headers(std::string_view resource_directory,
                     std::string_view name);

    Files &files;
    Toolchain &found;
    /* found.library_directories, as they are looked for */
    common::Owned<common::vector<std::string_view>> library_places;
};

/* the finder of each system.  `found` has its target and sysroot */
void linux_find(const ToolchainRequest &request, Search &search,
                Toolchain &found);
void darwin_find(const ToolchainRequest &request, Search &search,
                 Toolchain &found);
void msvc_find(const ToolchainRequest &request, Search &search,
               Toolchain &found);
void mingw_find(const ToolchainRequest &request, Search &search,
                Toolchain &found);
void wasm_find(const ToolchainRequest &request, Search &search,
               Toolchain &found);

/* A link's inputs around its own, as a system's rules add them.  In front of
   what is added is `directory`, for files */
class RuntimeList
{
  public:
    RuntimeList(const Toolchain &from, RuntimeInputs &to, Storage &strings)
        : toolchain(from), inputs(to), storage(strings)
    {
    }
    void start(std::string_view directory, std::string_view name)
    {
        inputs.before.push_back({.text = path(directory, name)});
    }
    void end(std::string_view directory, std::string_view name)
    {
        inputs.after.push_back({.text = path(directory, name)});
    }
    void library(std::string_view name)
    {
        inputs.after.push_back({.kind = LinkInputKind::Library, .text = name});
    }
    void state(LinkInputKind kind)
    {
        inputs.after.push_back({.kind = kind});
    }
    /* the C++ library itself, static or not */
    void cxx_library(const RuntimeUse &use, CxxLibrary library,
                     bool all_static);

  private:
    std::string_view path(std::string_view directory, std::string_view name)
    {
        for (const StartupFile &file : toolchain.startup_files)
            if (file.name == name)
                return file.path;
        return directory.empty() ? name
                                 : storage.text_join({directory, "/", name});
    }

    const Toolchain &toolchain;
    RuntimeInputs &inputs;
    Storage &storage;
};

/* the rules of each system; what they name is there, but for libraries */
void linux_runtime(const Toolchain &toolchain, const LinkOptions &link,
                   const RuntimeUse &use, CxxLibrary library,
                   RuntimeList &list);
void darwin_runtime(const RuntimeUse &use, RuntimeList &list);
void msvc_runtime(const RuntimeUse &use, RuntimeList &list);
void mingw_runtime(const Toolchain &toolchain, const LinkOptions &link,
                   const RuntimeUse &use, CxxLibrary library,
                   RuntimeInputs &inputs, RuntimeList &list);
void wasm_runtime(const Toolchain &toolchain, const LinkOptions &link,
                  const RuntimeUse &use, RuntimeInputs &inputs,
                  RuntimeList &list);

} // namespace vroom
#endif
