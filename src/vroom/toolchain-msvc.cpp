/*
 * toolchain-msvc.cpp: Visual Studio's C++ tools and a Windows SDK.
 *
 * Several versions of both can be there.  The newest that is whole is used: an
 * installer that was stopped, or a part that was removed, leaves the directory.
 */
#include "port/registry.h"
#include "toolchain-search.h"

namespace vroom
{

/* ---- the registry ---- */

/* "C:\Program Files\X\" as "C:/Program Files/X" */
static std::string_view with_slashes(char *path)
{
    size_t length = 0;
    for (; path[length]; length++)
        if (path[length] == '\\')
            path[length] = '/';
    std::string_view text(path, length);
    while (text.ends_with('/'))
        text.remove_suffix(1);
    return text;
}

WindowsPlaces windows_places_find(Storage &storage)
{
    WindowsPlaces places;
    std::array<char, 1024> path{};
    common::Owned<common::vector<std::string_view>> studios;
    for (const char *version : {"18.0", "17.0", "16.0", "15.0"})
        if (port::registry_string(R"(SOFTWARE\Microsoft\VisualStudio\SxS\VS7)",
                                  version, path.data(), path.size()))
            studios.push_back(storage.text_copy(with_slashes(path.data())));
    places.visual_studios = storage.array_copy<std::string_view>(studios);
    if (port::registry_string(
            R"(SOFTWARE\Microsoft\Windows Kits\Installed Roots)", "KitsRoot10",
            path.data(), path.size()))
        places.kits = storage.text_copy(with_slashes(path.data()));
    return places;
}

/* ---- the newest of each ---- */

namespace
{

struct Choice {
    std::string_view directory;
    std::string_view name; /* its version */
    Version version;
};

std::string_view architecture_name(const Target &target)
{
    return target.architecture == Architecture::A64 ? "arm64" : "x64";
}

/* the first of `needed` that `path` has not; empty: it is whole */
std::string_view lacking(Search &search, std::string_view path,
                         std::initializer_list<std::string_view> needed)
{
    for (const std::string_view name : needed)
        if (!search.exists(search.join({path, "/", name})))
            return name;
    return {};
}

/* one that is there; `lacks` is empty when it is whole */
void consider(Choice &best, const Choice &candidate, std::string_view lacks,
              ToolchainPart part, Search &search)
{
    if (!lacks.empty()) {
        search.note(part, Verdict::Incomplete, candidate.directory, lacks);
        return;
    }
    const bool is_better = best.directory.empty() ||
                           version_is_newer(candidate.version, best.version);
    const Choice &loser = is_better ? best : candidate;
    if (!loser.directory.empty())
        search.note(part, Verdict::Older, loser.directory);
    if (is_better)
        best = candidate;
}

/* the C++ tools of one Visual Studio */
void tools_consider(Choice &best, std::string_view studio, Search &search)
{
    const std::string_view parent = search.join({studio, "/VC/Tools/MSVC"});
    const common::VspanRange<const std::string_view> versions =
        search.names(parent);
    if (versions.empty())
        search.note(ToolchainPart::VisualStudio, Verdict::Absent, parent);
    for (const std::string_view name : versions) {
        Choice tools = {.directory = search.join({parent, "/", name}),
                        .name = name};
        if (version_parse(name, tools.version) && tools.version.suffix.empty())
            consider(best, tools,
                     lacking(search, tools.directory, {"include/vcruntime.h"}),
                     ToolchainPart::VisualStudio, search);
    }
}

/* ".../Microsoft Visual Studio/2022/BuildTools", for those the registry has
   not */
void installed_tools_consider(Choice &best, std::string_view programs,
                              Search &search)
{
    const std::string_view all =
        search.join({programs, "/Microsoft Visual Studio"});
    const common::VspanRange<const std::string_view> years = search.names(all);
    if (years.empty())
        search.note(ToolchainPart::VisualStudio, Verdict::Absent, all);
    for (const std::string_view year : years) {
        Version version;
        if (!version_parse(year, version))
            continue; /* "Installer", "Shared" */
        const std::string_view editions = search.join({all, "/", year});
        for (const std::string_view edition : search.names(editions))
            tools_consider(best, search.join({editions, "/", edition}), search);
    }
}

Choice tools_find(const ToolchainRequest &request, Search &search,
                  const Toolchain &found)
{
    Choice best;
    if (!found.sysroot.empty()) {
        tools_consider(best, found.sysroot, search);
    } else {
        for (const std::string_view studio : request.windows.visual_studios)
            tools_consider(best, search.join({studio}), search);
        for (const std::string_view programs : request.windows.program_files)
            installed_tools_consider(best, programs, search);
    }
    if (!best.directory.empty())
        search.note(ToolchainPart::VisualStudio, Verdict::Used, best.directory);
    else if (request.windows.visual_studios.empty() &&
             request.windows.program_files.empty() && found.sysroot.empty())
        search.note(ToolchainPart::VisualStudio, Verdict::Absent,
                    "INCLUDE and the registry");
    return best;
}

/* `directory` is the kits' own */
Choice sdk_newest(std::string_view directory, std::string_view architecture,
                  Search &search)
{
    Choice best;
    const std::string_view include = search.join({directory, "/Include"});
    const common::VspanRange<const std::string_view> versions =
        search.names(include);
    if (versions.empty())
        search.note(ToolchainPart::WindowsSdk, Verdict::Absent, include);
    for (const std::string_view name : versions) {
        Choice sdk = {.directory = search.join({include, "/", name}),
                      .name = name};
        if (!version_parse(name, sdk.version) || !sdk.version.suffix.empty())
            continue;
        std::string_view lacks =
            lacking(search, sdk.directory,
                    {"ucrt/stdio.h", "shared/winerror.h", "um/windows.h"});
        if (lacks.empty())
            lacks =
                lacking(search, directory,
                        {search.join({"Lib/", name, "/ucrt/", architecture}),
                         search.join({"Lib/", name, "/um/", architecture})});
        consider(best, sdk, lacks, ToolchainPart::WindowsSdk, search);
    }
    if (!best.directory.empty())
        search.note(ToolchainPart::WindowsSdk, Verdict::Used, best.directory);
    return best;
}

/* the directory "Windows Kits/10"; empty: nobody said where */
std::string_view kits_find(const ToolchainRequest &request, Search &search,
                           const Toolchain &found)
{
    if (!found.sysroot.empty())
        return search.below_sysroot({"/Windows Kits/10"});
    if (!request.windows.kits.empty())
        return search.join({request.windows.kits});
    for (const std::string_view programs : request.windows.program_files) {
        const std::string_view kits =
            search.join({programs, "/Windows Kits/10"});
        if (search.exists(kits))
            return kits;
    }
    search.note(ToolchainPart::WindowsSdk, Verdict::Absent,
                "INCLUDE and the registry");
    return {};
}

void c_headers(Search &search, std::string_view path)
{
    search.headers(HeaderOwner::CLibrary, IncludeKind::System, path);
}

} // namespace

void msvc_find(const ToolchainRequest &request, Search &search,
               Toolchain &found)
{
    const WindowsPlaces &places = request.windows;
    const bool headers_said = !places.include_directories.empty();
    const bool libraries_said = !places.library_directories.empty();
    search.compiler_headers(request.resource_directory);
    for (const std::string_view path : places.include_directories)
        c_headers(search, search.join({path}));
    for (const std::string_view path : places.library_directories)
        search.libraries(search.join({path}));
    if (headers_said && libraries_said)
        return;

    const std::string_view architecture = architecture_name(request.target);
    const Choice tools = tools_find(request, search, found);
    const std::string_view kits = kits_find(request, search, found);
    const Choice sdk =
        kits.empty() ? Choice() : sdk_newest(kits, architecture, search);
    if (!tools.directory.empty())
        for (const std::string_view part : {"", "/atlmfc"}) {
            const std::string_view base = search.join({tools.directory, part});
            if (!headers_said)
                c_headers(search, search.join({base, "/include"}));
            if (!libraries_said)
                search.libraries(search.join({base, "/lib/", architecture}));
        }
    if (sdk.directory.empty())
        return;
    if (!headers_said)
        for (const std::string_view part :
             {"/ucrt", "/shared", "/um", "/winrt", "/cppwinrt"})
            c_headers(search, search.join({sdk.directory, part}));
    if (!libraries_said)
        for (const std::string_view part : {"/ucrt/", "/um/"})
            search.libraries(
                search.join({kits, "/Lib/", sdk.name, part, architecture}));
}

void msvc_runtime(const LinkOptions &link, RuntimeList &list)
{
    /* The startup code is in the C library.  So clang keeps that for
       -nodefaultlibs, and leaves it out with the startup files */
    if (!link.runtime.startup_files)
        return;
    list.library("libcmt");
    list.library("oldnames");
}

} // namespace vroom
