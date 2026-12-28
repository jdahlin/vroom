/* toolchain-gcc.cpp: finding a GCC installation (toolchain-gcc.h). */
#include "toolchain-gcc.h"

namespace vroom
{

/* Where the C++ headers can be: with a cross compiler's own files, with the
   system's, or in the installation (MinGW-w64) */
static void cxx_headers_find(GccInstallation &gcc, std::string_view prefix,
                             Search &search)
{
    const std::string_view cross =
        search.join({"/", gcc.triple, "/include/c++/", gcc.version});
    const std::string_view native = search.join({"/include/c++/", gcc.version});
    for (const std::string_view place : {cross, native}) {
        const std::string_view path = search.join({prefix, place});
        if (!search.exists(path))
            continue;
        gcc.cxx_headers = path;
        gcc.cxx_headers_shown =
            search.join({gcc.directory, "/../../../..", place});
        return;
    }
    const std::string_view own = search.join({gcc.directory, "/include/c++"});
    if (search.exists(own))
        gcc.cxx_headers = gcc.cxx_headers_shown = own;
}

/* `directory` as an installation; false: it is none */
static bool gcc_read(GccInstallation &gcc, std::string_view prefix,
                     Search &search)
{
    if (!search.exists(search.join({gcc.directory, "/crtbegin.o"}))) {
        search.note(ToolchainPart::Gcc, Verdict::Incomplete, gcc.directory,
                    "crtbegin.o");
        return false;
    }
    cxx_headers_find(gcc, prefix, search);
    return true;
}

struct GccChoice {
    GccInstallation best;
    Version version;
};

static void gcc_consider(GccChoice &choice, const GccInstallation &gcc,
                         const Version &version, Search &search)
{
    GccInstallation &best = choice.best;
    const bool has_headers = !gcc.cxx_headers.empty();
    const bool best_has = !best.cxx_headers.empty();
    const bool is_better =
        best.directory.empty() ||
        (has_headers == best_has ? version_is_newer(version, choice.version)
                                 : has_headers);
    const GccInstallation &loser = is_better ? best : gcc;
    const bool headers_decided = has_headers != best_has;
    if (!loser.directory.empty())
        search.note(ToolchainPart::Gcc,
                    headers_decided ? Verdict::Incomplete : Verdict::Older,
                    loser.directory, headers_decided ? "include/c++" : "");
    if (is_better)
        choice = {.best = gcc, .version = version};
}

/* the last part of a path, and what is before it */
static std::string_view last_part(std::string_view path)
{
    path.remove_prefix(path.rfind('/') + 1);
    return path;
}
static std::string_view parent(std::string_view path)
{
    const size_t slash = path.rfind('/');
    return {path.data(), slash == path.npos ? 0 : slash};
}

GccInstallation gcc_find(const ToolchainRequest &request, Search &search,
                         common::VspanRange<const std::string_view> roots,
                         common::VspanRange<const std::string_view> triples)
{
    GccChoice choice;
    if (!request.gcc_directory.empty()) {
        std::string_view given = request.gcc_directory;
        while (given.ends_with('/'))
            given.remove_suffix(1);
        given = search.join({given});
        const std::string_view above = parent(given);
        choice.best = {.directory = given,
                       .triple = last_part(above),
                       .version = last_part(given)};
        if (!gcc_read(choice.best, parent(parent(parent(above))), search))
            return {};
        search.note(ToolchainPart::Gcc, Verdict::Used, given);
        return choice.best;
    }
    for (const std::string_view root : roots) {
        const std::string_view directory = search.below_sysroot({root});
        const common::VspanRange<const std::string_view> there =
            search.names(directory);
        if (there.empty())
            search.note(ToolchainPart::Gcc, Verdict::Absent, directory);
        for (const std::string_view triple : triples) {
            bool found = false;
            for (const std::string_view name : there)
                found = found || name == triple;
            if (!found)
                continue;
            const std::string_view versions =
                search.join({directory, "/", triple});
            for (const std::string_view name : search.names(versions)) {
                Version version;
                GccInstallation gcc = {.directory =
                                           search.join({versions, "/", name}),
                                       .triple = triple,
                                       .version = name};
                if (version_parse(name, version) &&
                    gcc_read(gcc, parent(parent(directory)), search))
                    gcc_consider(choice, gcc, version, search);
            }
        }
    }
    if (!choice.best.directory.empty())
        search.note(ToolchainPart::Gcc, Verdict::Used, choice.best.directory);
    return choice.best;
}

} // namespace vroom
