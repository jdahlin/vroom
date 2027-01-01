/*
 * toolchain.cpp: finding the parts that are not ours, and using them
 * (vroom/toolchain.h).  What is one system's own is in toolchain-SYSTEM.cpp.
 */
#include "vroom/toolchain.h"

#include <algorithm>

#include "common/buffer.h"
#include "toolchain-search.h"

namespace vroom
{

CxxLibrary cxx_library_default(const Target &target)
{
    switch (target.system) {
    case System::Darwin:
    case System::Wasi:
    case System::Emscripten:
        return CxxLibrary::Libcxx;
    case System::Windows:
        return target.abi == Abi::Microsoft ? CxxLibrary::Microsoft
                                            : CxxLibrary::Libstdcxx;
    case System::Linux:
    case System::None:
        break;
    }
    return CxxLibrary::Libstdcxx;
}

/* ---- headers ---- */

static bool is_wanted(HeaderOwner owner, const HeaderUse &use,
                      CxxLibrary library)
{
    switch (owner) {
    case HeaderOwner::Compiler:
        return use.compiler;
    case HeaderOwner::Libstdcxx:
        return use.cxx_library && library == CxxLibrary::Libstdcxx;
    case HeaderOwner::Libcxx:
        return use.cxx_library && library == CxxLibrary::Libcxx;
    case HeaderOwner::VroomCxx:
        return use.cxx_library && library == CxxLibrary::Vroom;
    case HeaderOwner::CLibrary:
        break;
    }
    return use.c_library;
}

static common::VspanRange<const IncludeDirectory>
headers_choose(const Toolchain &toolchain, const HeaderUse &use,
               CxxLibrary library, Storage &storage)
{
    common::Owned<common::vector<IncludeDirectory>> chosen;
    for (const SystemDirectory &header : toolchain.headers)
        if (is_wanted(header.owner, use, library))
            chosen.push_back(header.directory);
    return storage.array_copy<IncludeDirectory>(chosen);
}

common::VspanRange<const IncludeDirectory>
toolchain_headers(const Toolchain &toolchain, const HeaderUse &use,
                  CxxLibrary library, Storage &storage)
{
    if (!use.compiler || !use.c_library)
        return headers_choose(toolchain, use, library, storage);
    return use.cxx_library
               ? toolchain.usual_headers[static_cast<size_t>(library)]
               : toolchain.usual_headers.back();
}

static void usual_headers_make(Toolchain &toolchain)
{
    for (size_t i = 0; i < toolchain.usual_headers.size(); i++)
        toolchain.usual_headers[i] = headers_choose(
            toolchain, {.cxx_library = i + 1 < toolchain.usual_headers.size()},
            static_cast<CxxLibrary>(i), toolchain.storage);
}

/* ---- finding ---- */

static common::VspanRange<const std::string_view>
texts_copy(common::VspanRange<const std::string_view> texts, Storage &storage)
{
    common::Owned<common::vector<std::string_view>> copies;
    for (const std::string_view text : texts)
        copies.push_back(storage.text_copy(text));
    return storage.array_copy<std::string_view>(copies);
}

/* A toolchain outlives the command that it was found for, and may keep any
   text of the request: a directory that was named, or what was wrong with it */
static ToolchainRequest request_copy(const ToolchainRequest &request,
                                     Storage &storage)
{
    ToolchainRequest copy = request;
    for (std::string_view *text :
         {&copy.sysroot, &copy.resource_directory, &copy.cxx_directory,
          &copy.cxx_runtime, &copy.gcc_directory, &copy.gcc_root,
          &copy.sdk_directory, &copy.windows.kits})
        *text = storage.text_copy(*text);
    for (auto *texts :
         {&copy.prefixes, &copy.windows.visual_studios,
          &copy.windows.program_files, &copy.windows.include_directories,
          &copy.windows.library_directories})
        *texts = texts_copy(*texts, storage);
    return copy;
}

/* the startup files of all systems that have any */
static constexpr auto startup_names = std::to_array<std::string_view>(
    {"crt1.o", "Scrt1.o", "rcrt1.o", "crti.o", "crtn.o", "crtbegin.o",
     "crtbeginS.o", "crtbeginT.o", "crtend.o", "crtendS.o", "crt2.o",
     "dllcrt2.o"});

static void startup_files_place(Search &search, Toolchain &found)
{
    if (found.prefixes.empty())
        return;
    for (const std::string_view name : startup_names) {
        for (const std::string_view prefix : found.prefixes) {
            const std::string_view path = search.join({prefix, "/", name});
            if (!search.exists(path))
                continue;
            found.startup_files.push_back({.name = name, .path = path});
            break;
        }
    }
}

Result<Toolchain> toolchain_find(const ToolchainRequest &its_request,
                                 Files &files)
{
    Result<Toolchain> result;
    Toolchain &found = result.value;
    const ToolchainRequest request = request_copy(its_request, found.storage);
    found.target = {.architecture = request.target.architecture,
                    .system = request.target.system,
                    .abi = request.target.abi,
                    .c_library = request.target.c_library};
    /* (without a slash at the end: every path below it begins with one) */
    std::string_view sysroot = request.sysroot;
    while (sysroot.ends_with('/'))
        sysroot.remove_suffix(1);
    found.sysroot = found.storage.text_copy(sysroot);

    Search search(files, found);
    result.status = Status::Ok;
    switch (request.target.system) {
    case System::Linux:
        linux_find(request, search, found);
        break;
    case System::Darwin:
        darwin_find(request, search, found);
        break;
    case System::Windows:
        if (request.target.abi == Abi::Microsoft)
            msvc_find(request, search, found);
        else
            mingw_find(request, search, found);
        break;
    case System::Wasi:
    case System::Emscripten:
        wasm_find(request, search, found);
        break;
    case System::None:
        if (request.target.architecture == Architecture::Wasm32 ||
            request.target.architecture == Architecture::Wasm64) {
            wasm_find(request, search, found);
            break;
        }
        search.compiler_headers(request.resource_directory);
        break;
    }
    found.prefixes = request.prefixes;
    startup_files_place(search, found);
    usual_headers_make(found);
    found.dependencies = files.dependencies_take();
    return result;
}

/* ---- what is missing ---- */

static std::string_view part_name(ToolchainPart part)
{
    switch (part) {
    case ToolchainPart::CompilerHeaders:
        return "vroom's own headers were not";
    case ToolchainPart::CompilerRuntime:
        return "no runtime library of the compiler was";
    case ToolchainPart::CLibraryHeaders:
        return "no headers of a C library were";
    case ToolchainPart::Libstdcxx:
        return "no libstdc++ headers were";
    case ToolchainPart::Libcxx:
        return "no libc++ headers were";
    case ToolchainPart::VroomCxx:
        return "vroom's own C++ library was not";
    case ToolchainPart::StartupFiles:
        return "no startup files of a C library were";
    case ToolchainPart::Gcc:
        return "no GCC installation was";
    case ToolchainPart::MacosSdk:
        return "no macOS SDK was";
    case ToolchainPart::VisualStudio:
        return "no Visual Studio with a C++ compiler was";
    case ToolchainPart::WindowsSdk:
        break;
    }
    return "no Windows SDK was";
}

std::string_view toolchain_missing(const Toolchain &toolchain,
                                   ToolchainPart part, Storage &storage)
{
    common::Buffer text = {};
    common::buffer_append(&text, part_name(part));
    common::buffer_append(&text, " found; looked in ");
    uint32_t count = 0;
    bool is_there = false;
    for (const Candidate &candidate : toolchain.candidates) {
        if (candidate.part != part)
            continue;
        is_there = is_there || candidate.verdict == Verdict::Used;
        common::buffer_append(&text, count++ ? ", " : "");
        common::buffer_append(&text, candidate.path);
        if (candidate.verdict == Verdict::Incomplete) {
            common::buffer_append(&text, " (which has no ");
            common::buffer_append(&text, candidate.lacks);
            common::buffer_append(&text, ")");
        }
    }
    std::string_view message;
    if (count && !is_there)
        message = storage.text_copy({text.p, text.n});
    common::buffer_release(&text);
    return message;
}

std::string_view toolchain_headers_missing(const Toolchain &toolchain,
                                           const HeaderUse &use,
                                           CxxLibrary library, Storage &storage)
{
    std::string_view missing;
    /* what the others are in comes before them */
    for (const ToolchainPart part :
         {ToolchainPart::MacosSdk, ToolchainPart::VisualStudio,
          ToolchainPart::WindowsSdk})
        if (missing.empty())
            missing = toolchain_missing(toolchain, part, storage);
    if (missing.empty() && use.compiler)
        missing = toolchain_missing(toolchain, ToolchainPart::CompilerHeaders,
                                    storage);
    if (missing.empty() && use.c_library)
        missing = toolchain_missing(toolchain, ToolchainPart::CLibraryHeaders,
                                    storage);
    if (missing.empty() && use.cxx_library && library == CxxLibrary::Libcxx)
        missing = toolchain_missing(toolchain, ToolchainPart::Libcxx, storage);
    if (missing.empty() && use.cxx_library && library == CxxLibrary::Vroom)
        missing =
            toolchain_missing(toolchain, ToolchainPart::VroomCxx, storage);
    if (missing.empty() && use.cxx_library &&
        library == CxxLibrary::Libstdcxx) {
        missing = toolchain_missing(toolchain, ToolchainPart::Gcc, storage);
        if (missing.empty())
            missing =
                toolchain_missing(toolchain, ToolchainPart::Libstdcxx, storage);
    }
    return missing;
}

/* ---- a link ---- */

/* whether a link cannot do without the part */
static bool is_needed(const Toolchain &toolchain, ToolchainPart part,
                      const RuntimeUse &use)
{
    switch (part) {
    case ToolchainPart::MacosSdk:
    case ToolchainPart::VisualStudio:
    case ToolchainPart::WindowsSdk:
        return true;
    case ToolchainPart::Gcc:
        /* (LLVM-MinGW has GCC's files without a GCC) */
        return toolchain.compiler_directory.empty();
    case ToolchainPart::StartupFiles:
        return use.startup_files;
    case ToolchainPart::CompilerRuntime:
        /* (WebAssembly's gives little: a program may do without) */
        return use.default_libraries &&
               toolchain.target.system == System::Windows;
    case ToolchainPart::CompilerHeaders:
    case ToolchainPart::CLibraryHeaders:
    case ToolchainPart::Libstdcxx:
    case ToolchainPart::Libcxx:
    case ToolchainPart::VroomCxx:
        break;
    }
    return false;
}

/* the first of the parts that a link needs and that is not there */
static std::string_view link_missing(const Toolchain &toolchain,
                                     const RuntimeUse &use, Storage &storage)
{
    std::string_view missing;
    for (const ToolchainPart part :
         {ToolchainPart::MacosSdk, ToolchainPart::VisualStudio,
          ToolchainPart::WindowsSdk, ToolchainPart::Gcc,
          ToolchainPart::StartupFiles, ToolchainPart::CompilerRuntime})
        if (missing.empty() && is_needed(toolchain, part, use))
            missing = toolchain_missing(toolchain, part, storage);
    return missing;
}

Result<RuntimeInputs> toolchain_runtime(const Toolchain &toolchain,
                                        const LinkOptions &link,
                                        const RuntimeUse &use,
                                        CxxLibrary library, Storage &storage)
{
    Result<RuntimeInputs> result;
    result.status = Status::Ok;
    /* (another link makes the program) */
    if (link.kind == LinkOutput::Relocatable ||
        (!use.startup_files && !use.default_libraries))
        return result;
    std::string_view missing = link_missing(toolchain, use, storage);
    const Target &target = toolchain.target;
    const bool is_wasm = target.architecture == Architecture::Wasm32 ||
                         target.architecture == Architecture::Wasm64;
    if (missing.empty() && target.system == System::None && !is_wasm)
        missing = "the target has no system, so no startup files or libraries";
    if (!missing.empty()) {
        result.diagnostics.add({.severity = Severity::Error,
                                .id = "toolchain-missing",
                                .message = missing});
        result.status = Status::Failed;
        return result;
    }
    RuntimeList list(toolchain, result.value, storage);
    switch (toolchain.target.system) {
    case System::Linux:
        linux_runtime(toolchain, link, use, library, list);
        break;
    case System::Darwin:
        darwin_runtime(use, list);
        break;
    case System::Windows:
        if (toolchain.target.abi == Abi::Microsoft)
            msvc_runtime(use, list);
        else
            mingw_runtime(toolchain, link, use, library, result.value, list);
        break;
    case System::Wasi:
    case System::Emscripten:
        wasm_runtime(toolchain, link, use, result.value, list);
        break;
    case System::None:
        if (is_wasm)
            wasm_runtime(toolchain, link, use, result.value, list);
        break;
    }
    return result;
}

} // namespace vroom
