/*
 * toolchain-wasm.cpp: the systems that WebAssembly programs run in.
 *
 * Emscripten and the WASI SDK each are one sysroot with all in it, under the
 * target's name.  Neither is ever a part of the machine vroom runs on, so
 * without a sysroot little is found.
 */
#include "toolchain-search.h"

namespace vroom
{

namespace
{

/* What the target's directories can be called: WASI's first version got a
   number when a second came */
std::array<std::string_view, 2> system_names(const Target &target)
{
    if (target.system == System::Emscripten)
        return {"emscripten", {}};
    if (target.system == System::None)
        return {};
    return {"wasip1", "wasi"};
}

std::string_view architecture_name(const Target &target)
{
    return target.architecture == Architecture::Wasm64 ? "wasm64" : "wasm32";
}

void c_directory_add(Search &search, std::string_view path)
{
    search.headers(HeaderOwner::CLibrary, IncludeKind::System, path);
}

/* what the generated code calls: ours, or a clang's */
void compiler_runtime_find(const ToolchainRequest &request, Search &search,
                           Toolchain &found)
{
    if (request.resource_directory.empty())
        return;
    for (const std::string_view system : system_names(request.target)) {
        if (system.empty() || !found.compiler_runtime.empty())
            continue;
        const std::string_view path =
            search.join({request.resource_directory, "/lib/",
                         architecture_name(request.target), "-unknown-", system,
                         "/libclang_rt.builtins.a"});
        if (search.look(ToolchainPart::CompilerRuntime, path))
            found.compiler_runtime = path;
    }
}

} // namespace

void wasm_find(const ToolchainRequest &request, Search &search,
               Toolchain &found)
{
    /* the names that this sysroot uses; "/wasm32-wasip1" */
    std::string_view name;
    for (const std::string_view system : system_names(request.target)) {
        if (system.empty() || !name.empty())
            continue;
        const std::string_view candidate =
            search.join({"/", architecture_name(request.target), "-", system});
        if (search.exists(search.below_sysroot({"/lib", candidate})) ||
            search.exists(search.below_sysroot({"/include", candidate})))
            name = candidate;
    }
    /* Emscripten's own, which wrap those of the C library: emcc puts them in
       front, and they cannot do their work elsewhere */
    if (request.target.system == System::Emscripten)
        c_directory_add(search, search.below_sysroot({"/include/compat"}));
    if (!name.empty())
        search.headers(HeaderOwner::Libcxx, IncludeKind::System,
                       search.below_sysroot({"/include", name, "/c++/v1"}));
    search.headers(HeaderOwner::Libcxx, IncludeKind::System,
                   search.below_sysroot({"/include/c++/v1"}));
    search.compiler_headers(request.resource_directory);
    for (const std::string_view include : {"/local/include", "/include"}) {
        if (!name.empty())
            c_directory_add(search, search.below_sysroot({include, name}));
        c_directory_add(search, search.below_sysroot({include}));
    }
    /* (a WASI SDK has libraries for programs with C++ exceptions beside those
       without, which are the ones clang takes unasked) */
    if (!name.empty())
        search.libraries(search.below_sysroot({"/lib", name, "/noeh"}));
    search.libraries(search.below_sysroot({"/lib", name}));
    search.startup_files_find("crt1.o");
    compiler_runtime_find(request, search, found);
    if (found.startup_directory.empty())
        return;
    /* a program that is run once, and one whose functions are called */
    const std::string_view start = found.startup_directory;
    if (search.exists(search.join({start, "/crt1-command.o"})))
        found.command_start = "crt1-command.o";
    if (search.exists(search.join({start, "/crt1-reactor.o"})))
        found.reactor_start = "crt1-reactor.o";
}

void wasm_runtime(const Toolchain &toolchain, const LinkOptions &link,
                  const RuntimeUse &use, RuntimeInputs &inputs,
                  RuntimeList &list)
{
    if (use.startup_files) {
        if (use.is_reactor) {
            list.start(toolchain.startup_directory,
                       toolchain.reactor_start.empty()
                           ? "crt1-reactor.o"
                           : toolchain.reactor_start);
            inputs.entry = "_initialize";
        } else if (link.kind != LinkOutput::SharedLibrary) {
            list.start(toolchain.startup_directory,
                       toolchain.command_start.empty()
                           ? "crt1.o"
                           : toolchain.command_start);
        } else if (!toolchain.reactor_start.empty()) {
            list.start(toolchain.startup_directory, toolchain.reactor_start);
            inputs.entry = "_initialize";
        }
    }
    if (!use.default_libraries)
        return;
    if (use.is_cxx && use.cxx_library) {
        list.library("c++");
        list.library("c++abi");
    }
    if (use.threads)
        list.library("pthread");
    list.library("c");
    if (!toolchain.compiler_runtime.empty())
        list.end({}, toolchain.compiler_runtime);
}

} // namespace vroom
