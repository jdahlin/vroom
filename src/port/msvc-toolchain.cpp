/* Where the MSVC toolchain is installed (port/msvc-toolchain.h). */
#include "port/msvc-toolchain.h"
#include "port/fd.h"
#include "port/file.h"
#include <array>
#include <host/registry.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace port
{

namespace
{

/* "14.52.37025" against "14.44.35207": by the numbers of each part */
bool version_newer(const char *a, const char *b)
{
    while (*a || *b) {
        long x = strtol(a, const_cast<char **>(&a), 10);
        long y = strtol(b, const_cast<char **>(&b), 10);

        if (x != y)
            return x > y;
        if (*a == '.')
            a++;
        if (*b == '.')
            b++;
        if (!*a && !*b)
            break;
    }
    return false;
}

bool exists(const char *path)
{
    return !port::path_access(path, port::ACCESS_EXISTS);
}

/* the newest subdirectory of dir whose `marker` (relative to it) exists: its name in `name` */
bool newest_child(const char *dir, const char *marker, char *name, size_t cap)
{
    bool found = false;

    for (port::DirList list(dir); const char *entry = list.next();) {
        std::array<char, 2200> probe = {};

        if (entry[0] < '0' || entry[0] > '9')
            continue;
        snprintf(probe.data(), probe.size(), "%s/%s/%s", dir, entry, marker);
        if (!exists(probe.data()))
            continue;
        if (!found || version_newer(entry, name)) {
            snprintf(name, cap, "%s", entry);
            found = true;
        }
    }
    return found;
}

/* the tools of one Visual Studio install root: its newest MSVC version, when it has the compiler's headers */
bool vc_of(const char *root, char *vc, size_t cap, char *version, size_t vcap)
{
    MsvcPath tools = {};
    std::array<char, 64> name = {};

    snprintf(tools.data(), tools.size(), "%s/VC/Tools/MSVC", root);
    if (!newest_child(tools.data(), "include/vcruntime.h", name.data(),
                      name.size()))
        return false;
    snprintf(vc, cap, "%s/%s", tools.data(), name.data());
    snprintf(version, vcap, "%s", name.data());
    return true;
}

void slashes(char *path)
{
    for (; *path; path++)
        if (*path == '\\')
            *path = '/';
}

/* strip trailing separators */
void trim(char *path)
{
    size_t n = strlen(path);

    while (n && (path[n - 1] == '/' || path[n - 1] == '\\'))
        path[--n] = 0;
}

struct VcSearch {
    char *vc = nullptr;
    size_t cap = 0;
    std::array<char, 64> best_version = {};
    bool found = false;
};

/* the install root `candidate`, when its tools are newer than the best so far */
void vc_consider(VcSearch *s, const char *candidate)
{
    MsvcPath tools = {};
    std::array<char, 64> version = {};

    if (!vc_of(candidate, tools.data(), tools.size(), version.data(),
               version.size()))
        return;
    if (!s->found || version_newer(version.data(), s->best_version.data())) {
        snprintf(s->vc, s->cap, "%s", tools.data());
        snprintf(s->best_version.data(), s->best_version.size(), "%s",
                 version.data());
        s->found = true;
    }
}

bool find_vc(char *vc, size_t cap)
{
    VcSearch search = {.vc = vc, .cap = cap};
    MsvcPath root = {};

    /* the registry: a full install of each Visual Studio version */
    for (const char *v : {"18.0", "17.0", "16.0", "15.0"})
        if (::host::registry_string(
                R"(SOFTWARE\Microsoft\VisualStudio\SxS\VS7)", v, root.data(),
                root.size())) {
            trim(root.data());
            slashes(root.data());
            vc_consider(&search, root.data());
        }
    /* the standard places: <Program Files>/Microsoft Visual Studio/<year or version>/<edition>, Build Tools too */
    for (const char *variable : {"ProgramFiles", "ProgramFiles(x86)"}) {
        const char *base = getenv(variable);
        MsvcPath studio = {};

        if (!base || !*base)
            continue;
        snprintf(studio.data(), studio.size(), "%s/Microsoft Visual Studio",
                 base);
        slashes(studio.data());
        for (port::DirList years(studio.data());
             const char *year = years.next();) {
            MsvcPath edition_dir = {};

            if (year[0] < '0' || year[0] > '9')
                continue;
            snprintf(edition_dir.data(), edition_dir.size(), "%s/%s",
                     studio.data(), year);
            for (port::DirList editions(edition_dir.data());
                 const char *edition = editions.next();) {
                if (edition[0] == '.')
                    continue;
                snprintf(root.data(), root.size(), "%s/%s", edition_dir.data(),
                         edition);
                vc_consider(&search, root.data());
            }
        }
    }
    return search.found;
}

bool find_sdk(char *sdk, size_t cap, char *version, size_t vcap)
{
    MsvcPath root = {};
    std::array<char, 1200> include = {};

    if (::host::registry_string(
            R"(SOFTWARE\Microsoft\Windows Kits\Installed Roots)", "KitsRoot10",
            root.data(), root.size())) {
        trim(root.data());
        slashes(root.data());
    } else {
        const char *base = getenv("ProgramFiles(x86)");

        if (!base || !*base)
            return false;
        snprintf(root.data(), root.size(), "%s/Windows Kits/10", base);
        slashes(root.data());
    }
    snprintf(include.data(), include.size(), "%s/Include", root.data());
    if (!newest_child(include.data(), "ucrt/stdio.h", version, vcap))
        return false;
    snprintf(sdk, cap, "%s", root.data());
    return true;
}

} // namespace

bool msvc_toolchain_find(MsvcToolchain *out)
{
    static MsvcToolchain cached;
    static int state; /* 0: not looked for, 1: found, 2: not found */

    if (!state) {
        bool ok =
            find_vc(cached.vc.data(), cached.vc.size()) &&
            find_sdk(cached.sdk.data(), cached.sdk.size(),
                     cached.sdk_version.data(), cached.sdk_version.size());
        state = 2;
        if (ok)
            state = 1;
    }
    if (state != 1)
        return false;
    *out = cached;
    return true;
}

size_t msvc_include_directories(MsvcPaths &dirs)
{
    MsvcToolchain t;
    size_t n = 0;

    if (!msvc_toolchain_find(&t))
        return 0;
    snprintf(dirs[n].data(), dirs[n].size(), "%s/include", t.vc.data());
    n++;
    for (const char *part : {"ucrt", "shared", "um"}) {
        snprintf(dirs[n].data(), dirs[n].size(), "%s/Include/%s/%s",
                 t.sdk.data(), t.sdk_version.data(), part);
        n++;
    }
    return n;
}

size_t msvc_library_directories(MsvcPaths &dirs)
{
    MsvcToolchain t;
    size_t n = 0;

    if (!msvc_toolchain_find(&t))
        return 0;
    snprintf(dirs[n].data(), dirs[n].size(), "%s/lib/x64", t.vc.data());
    n++;
    snprintf(dirs[n].data(), dirs[n].size(), "%s/Lib/%s/ucrt/x64", t.sdk.data(),
             t.sdk_version.data());
    n++;
    snprintf(dirs[n].data(), dirs[n].size(), "%s/Lib/%s/um/x64", t.sdk.data(),
             t.sdk_version.data());
    n++;
    return n;
}

} // namespace port
