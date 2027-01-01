/* toolchain-search.cpp: looking for a toolchain's parts (toolchain-search.h). */
#include "toolchain-search.h"

#include "common/checked-arithmetic.h"

namespace vroom
{

bool version_parse(std::string_view name, Version &version)
{
    version = {};
    size_t count = 0;
    while (!name.empty() && count < version.numbers.size()) {
        uint32_t &number = version.numbers[count];
        size_t digits = 0;
        for (;
             digits < name.size() && name[digits] >= '0' && name[digits] <= '9';
             digits++)
            if (!common::checked_multiply(number, 10, &number) ||
                !common::checked_add(number, name[digits] - '0', &number))
                return false;
        if (!digits)
            return false;
        name.remove_prefix(digits);
        count++;
        if (!name.starts_with('.'))
            break;
        name.remove_prefix(1);
        if (name.empty())
            return false;
    }
    version.suffix = name;
    return count && (name.empty() || name.starts_with('-'));
}

bool version_is_newer(const Version &a, const Version &b)
{
    if (a.numbers != b.numbers)
        return a.numbers > b.numbers;
    if (a.suffix.empty() || b.suffix.empty())
        return a.suffix.empty() && !b.suffix.empty();
    return a.suffix > b.suffix;
}

std::string_view
Search::below_sysroot(std::initializer_list<std::string_view> parts)
{
    return join({found.sysroot, join(parts)});
}

bool Search::look(ToolchainPart part, std::string_view path)
{
    const bool there = files.exists(path);
    note(part, there ? Verdict::Used : Verdict::Absent, path);
    return there;
}

static ToolchainPart part_of(HeaderOwner owner)
{
    switch (owner) {
    case HeaderOwner::Compiler:
        return ToolchainPart::CompilerHeaders;
    case HeaderOwner::Libstdcxx:
        return ToolchainPart::Libstdcxx;
    case HeaderOwner::Libcxx:
        return ToolchainPart::Libcxx;
    case HeaderOwner::VroomCxx:
        return ToolchainPart::VroomCxx;
    case HeaderOwner::CLibrary:
        break;
    }
    return ToolchainPart::CLibraryHeaders;
}

bool Search::headers(HeaderOwner owner, IncludeKind kind, std::string_view path,
                     std::string_view shown)
{
    if (!look(part_of(owner), path))
        return false;
    found.headers.push_back(
        {.owner = owner, .directory = {.kind = kind, .path = shown}});
    return true;
}

bool Search::own_headers(std::string_view resource_directory,
                         std::string_view name)
{
    return headers(HeaderOwner::Compiler, IncludeKind::System,
                   join({resource_directory, name}));
}

void Search::compiler_headers(std::string_view resource_directory)
{
    if (resource_directory.empty())
        return;
    /* (its <arm_neon.h> is written for our builtins, so it is before a
       clang's) */
    const bool is_a64 = found.target.architecture == Architecture::A64;
    const bool is_windows_a64 =
        is_a64 && found.target.system == System::Windows;
    if (is_a64 && !is_windows_a64)
        own_headers(resource_directory, "/headers");
    /* a clang's, whole */
    if (own_headers(resource_directory, "/include"))
        return;
    own_headers(resource_directory, "/headers/freestanding");
    /* (Windows' <float.h> and the like must be the freestanding ones) */
    if (is_windows_a64)
        own_headers(resource_directory, "/headers");
    if (found.target.architecture == Architecture::X64)
        own_headers(resource_directory, "/headers/x86");
}

bool Search::libraries(std::string_view path, std::string_view shown)
{
    if (!files.exists(path))
        return false;
    found.library_directories.push_back(shown);
    library_places.push_back(path);
    return true;
}

void Search::startup_files_find(std::string_view name)
{
    for (uint32_t i = 0; i < library_places.size(); i++) {
        const std::string_view directory = library_places[i];
        if (!files.exists(join({directory, "/", name}))) {
            note(ToolchainPart::StartupFiles, Verdict::Incomplete, directory,
                 name);
            continue;
        }
        note(ToolchainPart::StartupFiles, Verdict::Used, directory);
        found.startup_directory = found.library_directories[i];
        return;
    }
}

void RuntimeList::cxx_library(const RuntimeUse &use, CxxLibrary library,
                              bool all_static)
{
    if (!use.is_cxx || !use.cxx_library)
        return;
    const bool alone = use.cxx_library_is_static && !all_static;
    if (alone)
        state(LinkInputKind::PreferStatic);
    if (library == CxxLibrary::Vroom)
        this->library("c++abi"); /* (what it throws with, until SL8 of
                                     doc/PLAN-std-library.md) */
    else
        this->library(library == CxxLibrary::Libcxx ? "c++" : "stdc++");
    if (alone)
        state(LinkInputKind::PreferShared);
}

} // namespace vroom
