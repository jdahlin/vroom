/* target-triple.cpp: reading a target triple (target-triple.h). */
#include "target-triple.h"

#include <array>

#include "text.h"

namespace command
{

static bool architecture_parse(std::string_view name,
                               vroom::Architecture &architecture)
{
    if (name == "x86_64" || name == "amd64")
        architecture = vroom::Architecture::X64;
    else if (name == "aarch64" || name == "arm64")
        architecture = vroom::Architecture::A64;
    else if (name == "wasm32")
        architecture = vroom::Architecture::Wasm32;
    else if (name == "wasm64")
        architecture = vroom::Architecture::Wasm64;
    else
        return false;
    return true;
}

static bool system_parse(std::string_view name, vroom::System &system)
{
    /* (macosx14.0, darwin23: a version may follow) */
    if (name.starts_with("linux"))
        system = vroom::System::Linux;
    else if (name.starts_with("macos") || name.starts_with("darwin"))
        system = vroom::System::Darwin;
    else if (name.starts_with("windows") || name.starts_with("mingw"))
        system = vroom::System::Windows;
    else if (name.starts_with("wasi"))
        system = vroom::System::Wasi;
    else if (name == "emscripten")
        system = vroom::System::Emscripten;
    else if (name == "none" || name == "elf")
        system = vroom::System::None;
    else
        return false;
    return true;
}

/* ARCHITECTURE[-VENDOR][-SYSTEM[-ENVIRONMENT]]: the system is the first part
   after the architecture that names one, since the vendor may be left out */
bool target_triple_parse(std::string_view triple, vroom::Target &target)
{
    size_t end = triple.find('-');
    if (!architecture_parse(end == triple.npos ? triple
                                               : text_first(triple, end),
                            target.architecture))
        return false;
    bool found = false;
    std::string_view system, environment;
    while (end != triple.npos) {
        const size_t start = end + 1;
        end = triple.find('-', start);
        const std::string_view part = text_first(
            text_after(triple, start), end == triple.npos ? end : end - start);
        if (found) {
            environment = part;
        } else {
            system = part;
            found = system_parse(part, target.system);
        }
    }
    /* (Android and x32 are not among those we know) */
    const bool is_linux = target.system == vroom::System::Linux;
    if (is_linux && !environment.empty() && environment != "gnu" &&
        environment != "musl")
        return false;
    target.c_library = is_linux && environment == "musl" ? vroom::CLibrary::Musl
                                                         : vroom::CLibrary::Gnu;
    const bool microsoft = target.system == vroom::System::Windows &&
                           !system.starts_with("mingw") &&
                           !environment.starts_with("gnu");
    target.abi = microsoft ? vroom::Abi::Microsoft : vroom::Abi::Itanium;
    /* (a machine alone, "amd64", or one with nothing known on it,
       "wasm32-unknown-unknown": code for no system) */
    if (!found && (system.empty() || system == "unknown")) {
        target.system = vroom::System::None;
        return true;
    }
    return found;
}

SystemRelease target_triple_macos_release(std::string_view triple)
{
    static constexpr std::array<std::string_view, 3> names = {
        "-macosx", "-macos", "-darwin"};
    for (const std::string_view name : names) {
        const size_t at = triple.find(name);
        if (at == triple.npos)
            continue;
        std::string_view rest = text_after(triple, at + name.size());
        const std::string_view version = text_cut(rest, '-');
        if (version.find_first_not_of("0123456789.") != version.npos)
            return {};
        return {.version = version, .is_kernel = name == "-darwin"};
    }
    return {};
}

} // namespace command
