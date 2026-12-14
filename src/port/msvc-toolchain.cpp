/* Where the MSVC toolchain is installed (port/msvc-toolchain.h). */
#include "port/msvc-toolchain.h"
#include "port/fd.h"
#include "port/file.h"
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
        char probe[2200];

        if (entry[0] < '0' || entry[0] > '9')
            continue;
        snprintf(probe, sizeof probe, "%s/%s/%s", dir, entry, marker);
        if (!exists(probe))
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
    char tools[1100], name[64];

    snprintf(tools, sizeof tools, "%s/VC/Tools/MSVC", root);
    if (!newest_child(tools, "include/vcruntime.h", name, sizeof name))
        return false;
    snprintf(vc, cap, "%s/%s", tools, name);
    snprintf(version, vcap, "%s", name);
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
    char *vc;
    size_t cap;
    char best_version[64];
    bool found;
};

/* the install root `candidate`, when its tools are newer than the best so far */
void vc_consider(VcSearch *s, const char *candidate)
{
    char tools[1100], version[64];

    if (!vc_of(candidate, tools, sizeof tools, version, sizeof version))
        return;
    if (!s->found || version_newer(version, s->best_version)) {
        snprintf(s->vc, s->cap, "%s", tools);
        snprintf(s->best_version, sizeof s->best_version, "%s", version);
        s->found = true;
    }
}

bool find_vc(char *vc, size_t cap)
{
    VcSearch search = {vc, cap, "", false};
    char root[1100];

    /* the registry: a full install of each Visual Studio version */
    for (const char *v : {"18.0", "17.0", "16.0", "15.0"})
        if (::host::registry_string(
                "SOFTWARE\\Microsoft\\VisualStudio\\SxS\\VS7", v, root,
                sizeof root)) {
            trim(root);
            slashes(root);
            vc_consider(&search, root);
        }
    /* the standard places: <Program Files>/Microsoft Visual Studio/<year or version>/<edition>, Build Tools too */
    for (const char *variable : {"ProgramFiles", "ProgramFiles(x86)"}) {
        const char *base = getenv(variable);
        char studio[1100];

        if (!base || !*base)
            continue;
        snprintf(studio, sizeof studio, "%s/Microsoft Visual Studio", base);
        slashes(studio);
        for (port::DirList years(studio); const char *year = years.next();) {
            char edition_dir[1100];

            if (year[0] < '0' || year[0] > '9')
                continue;
            snprintf(edition_dir, sizeof edition_dir, "%s/%s", studio, year);
            for (port::DirList editions(edition_dir);
                 const char *edition = editions.next();) {
                if (edition[0] == '.')
                    continue;
                snprintf(root, sizeof root, "%s/%s", edition_dir, edition);
                vc_consider(&search, root);
            }
        }
    }
    return search.found;
}

bool find_sdk(char *sdk, size_t cap, char *version, size_t vcap)
{
    char root[1100], include[1200];

    if (::host::registry_string(
            "SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", "KitsRoot10",
            root, sizeof root)) {
        trim(root);
        slashes(root);
    } else {
        const char *base = getenv("ProgramFiles(x86)");

        if (!base || !*base)
            return false;
        snprintf(root, sizeof root, "%s/Windows Kits/10", base);
        slashes(root);
    }
    snprintf(include, sizeof include, "%s/Include", root);
    if (!newest_child(include, "ucrt/stdio.h", version, vcap))
        return false;
    snprintf(sdk, cap, "%s", root);
    return true;
}

} // namespace

bool msvc_toolchain_find(MsvcToolchain *out)
{
    static MsvcToolchain cached;
    static int state; /* 0: not looked for, 1: found, 2: not found */

    if (!state) {
        bool ok = find_vc(cached.vc, sizeof cached.vc) &&
                  find_sdk(cached.sdk, sizeof cached.sdk, cached.sdk_version,
                           sizeof cached.sdk_version);
        state = 2;
        if (ok)
            state = 1;
    }
    if (state != 1)
        return false;
    *out = cached;
    return true;
}

int msvc_include_directories(char (*dirs)[1100], int capacity)
{
    MsvcToolchain t;
    int n = 0;

    if (capacity < 4 || !msvc_toolchain_find(&t))
        return 0;
    snprintf(dirs[n++], 1100, "%s/include", t.vc);
    snprintf(dirs[n++], 1100, "%s/Include/%s/ucrt", t.sdk, t.sdk_version);
    snprintf(dirs[n++], 1100, "%s/Include/%s/shared", t.sdk, t.sdk_version);
    snprintf(dirs[n++], 1100, "%s/Include/%s/um", t.sdk, t.sdk_version);
    return n;
}

int msvc_library_directories(char (*dirs)[1100], int capacity)
{
    MsvcToolchain t;
    int n = 0;

    if (capacity < 3 || !msvc_toolchain_find(&t))
        return 0;
    snprintf(dirs[n++], 1100, "%s/lib/x64", t.vc);
    snprintf(dirs[n++], 1100, "%s/Lib/%s/ucrt/x64", t.sdk, t.sdk_version);
    snprintf(dirs[n++], 1100, "%s/Lib/%s/um/x64", t.sdk, t.sdk_version);
    return n;
}

} // namespace port
