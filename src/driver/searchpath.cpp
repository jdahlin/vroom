/*
 * searchpath.c: the include search path of a job, in clang's order: -iquote, -I, CPATH, -isystem,
 * C_INCLUDE_PATH, the target's system headers, -idirafter.
 *
 * driver_searchpath_alloc sizes one per-thread array for the longest command line seen (each list
 * holds at most argc entries); the option loop fills the lists and driver_searchpath_build merges
 * them into job->search_directories, dropping exact duplicates from -I on and recording the boundaries the
 * preprocessor needs (po.nquote, nsys1, the extern "C" range xc0..xc1 that shows as flags in line
 * markers).  The order is observable in `-H`, `-M` and in which header is found, and is checked
 * against clang by vcc-diff.py hdr and deps: change it only against clang.  vcc's own headers
 * (VCC_INCDIR) go before clang's resource directory, so arm_neon.h and stdatomic.h are ours.  On
 * Darwin this also finds SDKSettings.json, which clang lists first among the dependencies.  Windows
 * (MinGW-w64) takes its system directories from --sysroot, as clang's MinGW toolchain does.
 */
module;

#include <array>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* clang++'s libstdc++ headers on a hosted Linux: the GCC installation SYSROOT/usr/lib/gcc/TRIPLE/N (the highest N
   whose include/c++/N exists), its headers at ../../../../include/c++/N, the multiarch ones at
   ../../../../include/TRIPLE/c++/N and backward/, each spelled as clang prints it (-v, -H) and only if present */
struct LibstdcxxDirectories {
    std::array<std::array<char, 4200>, 4> path;
    size_t count;
};

/* the highest GCC version N of TRIPLE whose /usr/lib/gcc/TRIPLE/N and /usr/include/c++/N exist below sysroot
   (empty: the host's): fills found */
static bool libstdcxx_for_triple(const char *sysroot, const char *triple,
                                 LibstdcxxDirectories &found)
{
    // TODO: #2160 a directory named 11.2.1 is not found
    for (int version = 30; version >= 4; version--) {
        std::array<char, 4096> gcc{};
        std::array<char, 4200> probe{};

        snprintf(gcc.data(), gcc.size(), "%s/usr/lib/gcc/%s/%d", sysroot,
                 triple, version);
        snprintf(probe.data(), probe.size(), "%s/usr/include/c++/%d", sysroot,
                 version);
        if (port::path_access(gcc.data(), port::ACCESS_EXISTS) ||
            port::path_access(probe.data(), port::ACCESS_EXISTS))
            continue;
        snprintf(found.path[0].data(), found.path[0].size(),
                 "%s/../../../../include/c++/%d", gcc.data(), version);
        found.count = 1;
        snprintf(probe.data(), probe.size(), "%s/usr/include/c++/%d/%s",
                 sysroot, version, triple);
        if (!port::path_access(probe.data(), port::ACCESS_EXISTS)) {
            snprintf(found.path[found.count].data(), found.path[0].size(),
                     "%s/../../../../include/c++/%d/%s", gcc.data(), version,
                     triple);
            found.count++;
        }
        snprintf(probe.data(), probe.size(), "%s/usr/include/%s/c++/%d",
                 sysroot, triple, version);
        if (!port::path_access(probe.data(), port::ACCESS_EXISTS)) {
            snprintf(found.path[found.count].data(), found.path[0].size(),
                     "%s/../../../../include/%s/c++/%d", gcc.data(), triple,
                     version);
            found.count++;
        }
        snprintf(found.path[found.count].data(), found.path[0].size(),
                 "%s/../../../../include/c++/%d/backward", gcc.data(), version);
        found.count++;
        return true;
    }
    return false;
}

[[maybe_unused]] static LibstdcxxDirectories
libstdcxx_directories(const char *sysroot, bool x64)
{
    static constexpr std::array<const char *, 3> x64_triples{
        "x86_64-linux-gnu", "x86_64-pc-linux-gnu", "x86_64-redhat-linux"};
    static constexpr std::array<const char *, 2> a64_triples{
        "aarch64-linux-gnu", "aarch64-redhat-linux"};
    LibstdcxxDirectories found{};

    if (x64) {
        for (const char *triple : x64_triples)
            if (libstdcxx_for_triple(sysroot, triple, found))
                return found;
        return found;
    }
    for (const char *triple : a64_triples)
        if (libstdcxx_for_triple(sysroot, triple, found))
            return found;
    return found;
}

/* CPATH-style lists (kept out of driver_job_run: its size decides how clang
   compiles the argument loop; vbench pp +3.7 % instructions inline) */
static VNOINLINE size_t searchpath_environment_count(const char *v)
{
    size_t k = 0;
    if (v && *v) {
        k = 1;
    } else {
        k = 0;
    }

    for (; v && *v; v++)
        k += *v == ':';
    return k;
}

/* the elements of v appended to all[n..] (not repeating one from nquote on); an
   empty element is the current directory.  slot: which per-thread copy holds them */
static VNOINLINE int searchpath_environment_split(const char *v,
                                                  const char **all, int n,
                                                  int nquote, int slot)
{
    static thread_local char *copy[2];
    char *s = nullptr, *t = nullptr;

    if (!v || !*v)
        return n;
    free(copy[slot]);
    copy[slot] = s = strdup(v);
    for (; s; s = t) {
        const char *d = nullptr;
        int dup = 0;

        if ((t = strchr(s, ':')))
            *t++ = 0;
        if (*s) {
            d = s;
        } else {
            d = ".";
        }
        for (int j = nquote; j < n; j++)
            dup |= !strcmp(all[j], d);
        if (!dup)
            all[n++] = d;
    }
    return n;
}

/* each list holds at most argc entries, all of them plus the defaults: one
   per-thread allocation, grown to the longest command line seen */
void searchpath_alloc(driver::Job *job, int argc,
                      const driver::Environment *env)
{
    static thread_local const char **dirv;
    static thread_local size_t dircap;
    job->cpath_value = driver::environment_get(env, "CPATH"),
    job->c_include_path_value = driver::environment_get(env, "C_INCLUDE_PATH");
    size_t nenvd =
        driver::searchpath_environment_count(job->cpath_value) +
        driver::searchpath_environment_count(job->c_include_path_value);
    /* cl's INCLUDE: semicolon separated */
    if (const char *include = driver::environment_get(env, "INCLUDE")) {
        for (; *include; include++)
            nenvd += *include == ';';
        nenvd++;
    }
    size_t per = static_cast<size_t>(argc) + 64 + nenvd;

    if (5 * per > dircap) {
        free(dirv);
        dircap = 5 * per;
        dirv = static_cast<const char **>(malloc(dircap * sizeof(*dirv)));
    }
    job->quote_directories = dirv, job->include_directories = dirv + per,
    job->system_directories = dirv + 2 * per,
    job->after_directories = dirv + 3 * per,
    job->search_directories = dirv + 4 * per;
}

/* whether two spellings name one directory: a '/' at the end is none */
static bool same_directory(const char *a, const char *b)
{
    size_t m = strlen(a), n = strlen(b);

    while (m > 1 && a[m - 1] == '/')
        m--;
    while (n > 1 && b[n - 1] == '/')
        n--;
    return m == n && !memcmp(a, b, m);
}

/* d at the end of the search path, unless it is there already.  As clang and
   GCC, a system directory named by -I too stays where the system's is and the
   -I is dropped: -I/usr/include would put the C library's headers ahead of the
   C++ library's, whose #include_next then finds none. */
static VNOINLINE void searchpath_add(driver::Job *job, const char *d)
{
    pp::Opts &options = job->pp_options;

    for (int j = options.nquote; j < job->search_count; j++) {
        if (!same_directory(job->search_directories[j], d))
            continue;
        if (!options.nsys1 || j >= options.nsys1 - 1)
            return;
        for (int k = j + 1; k < job->search_count; k++)
            job->search_directories[k - 1] = job->search_directories[k];
        job->search_count--;
        options.nsys1--;
        options.xc0 -= options.xc0 > j;
        options.xc1 -= options.xc1 > j;
        break;
    }
    job->search_directories[job->search_count++] = d;
}

const char *darwin_sdk(const char *named, const driver::Environment *env)
{
    if (named && *named)
        return named;
    const char *root = driver::environment_get(env, "SDKROOT");
    /* (clang's rule: an absolute directory that exists, and not "/") */
    if (root && *root == '/' && root[1] &&
        !port::path_access(root, port::ACCESS_EXISTS))
        return root;
    static constexpr std::array installed{
        "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk",
        "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/"
        "Developer/SDKs/MacOSX.sdk"};
    for (const char *sdk : installed)
        if (!port::path_access(sdk, port::ACCESS_EXISTS))
            return sdk;
    return installed[0];
}

/* The headers beside an installed v++ (cmake --install: PREFIX/bin/v++, PREFIX/lib/vcc/NAME), wherever PREFIX is;
   empty in a build tree, which reads them where it was configured */
struct InstalledHeaders {
    std::array<char, 4096> own{};      /* VCC_INCDIR's */
    std::array<char, 4096> resource{}; /* VCC_RESDIR's */
};

static InstalledHeaders installed_headers_find()
{
    InstalledHeaders found;
    std::array<char, 4000> program{};

    if (port::process_executable(program.data(), program.size()) <= 0)
        return found;
    for (int k = 0; k < 2; k++) { /* v++, then bin */
        char *slash = port::path_last_separator(program.data());
        if (!slash)
            return found;
        *slash = 0;
    }
    snprintf(found.own.data(), found.own.size(), "%s/lib/vcc/headers",
             program.data());
    if (port::path_access(found.own.data(), port::ACCESS_EXISTS)) {
        found.own[0] = 0;
        return found;
    }
    snprintf(found.resource.data(), found.resource.size(), "%s/lib/vcc/include",
             program.data());
    return found;
}

static const InstalledHeaders &installed_headers()
{
    static thread_local bool known;
    static thread_local InstalledHeaders headers;

    if (!known) {
        headers = installed_headers_find();
        known = true;
    }
    return headers;
}

/* vcc's own headers */
static const char *own_headers()
{
    if (installed_headers().own[0])
        return installed_headers().own.data();
    return VCC_INCDIR;
}

/* a directory of them: "freestanding", "x86" */
static const char *own_headers_part(const char *part, char (&out)[4200])
{
    snprintf(out, sizeof(out), "%s/%s", own_headers(), part);
    return out;
}

void searchpath_build(driver::Job *job, const driver::Environment *env)
{
    /* search path: -iquote, -I, -isystem, -idirafter; duplicates dropped (searchpath_add) */
    for (const auto *quote_directory :
         common::vspan(job->quote_directories, job->quote_count))
        job->search_directories[job->search_count++] = quote_directory;
    job->pp_options.nquote = job->search_count;
#define ADD(d) searchpath_add(job, d)
    job->pp_options.nsys1 = 0;
    for (int k = 0; k < job->include_count; k++)
        ADD(job->include_directories[k]);
    job->search_count = driver::searchpath_environment_split(
        job->cpath_value, job->search_directories, job->search_count,
        job->pp_options.nquote, 0); /* CPATH: after -I, as clang */
    job->pp_options.nsys1 = job->search_count + 1;
    for (int k = 0; k < job->system_count; k++) {
        /* vcc's own headers (arm_neon.h) go before the clang resource directory */
        if (strstr(job->system_directories[k], "/lib/clang/") &&
            strlen(job->system_directories[k]) > 8 &&
            !strcmp(job->system_directories[k] +
                        strlen(job->system_directories[k]) - 8,
                    "/include"))
            ADD(own_headers());
        ADD(job->system_directories[k]);
    }
    job->search_count = driver::searchpath_environment_split(
        job->c_include_path_value, job->search_directories, job->search_count,
        job->pp_options.nquote, 1); /* C_INCLUDE_PATH: after -isystem */
    if (job->darwin && !job->no_standard_includes) {
        /* clang's order on macOS, vcc's own headers in place of its resource
           directory: libc++, /usr/local/include, the compiler's, the SDK's */
        char (*system)[4200] = job->sysroot_directories;
        const char *sdk = driver::darwin_sdk(job->sysroot, env);
        if (!strcmp(sdk, "/"))
            sdk = "";

        /* (<stdatomic.h>, <arm_neon.h>, <arm_acle.h> ahead of the SDK's) */
        ADD(own_headers());
        if (job->cxx && !job->no_standard_cxx_includes) {
            snprintf(system[0], sizeof(system[0]), "%s/usr/include/c++/v1",
                     sdk);
            ADD(system[0]);
        }
        snprintf(system[1], sizeof(system[1]), "%s/usr/local/include", sdk);
        if (!port::path_access(system[1], port::ACCESS_EXISTS))
            ADD(system[1]);
        if (job->no_builtin_includes)
            ;
        else if (job->resource_dir) {
            snprintf(system[3], sizeof(system[3]), "%s/include",
                     job->resource_dir);
            ADD(system[3]);
        } else {
            ADD(own_headers_part("freestanding", system[3]));
        }
        snprintf(system[2], sizeof(system[2]), "%s/usr/include", sdk);
        job->pp_options.xc0 = job->search_count;
        ADD(system[2]);
        job->pp_options.xc1 = job->search_count;

        static thread_local std::array<std::array<char, 4200>, 2> frameworks;
        static thread_local std::array<const char *, 2> framework_directories;
        static constexpr std::array names{"Frameworks", "SubFrameworks"};
        for (size_t k = 0; k < names.size(); k++) {
            snprintf(frameworks[k].data(), frameworks[k].size(),
                     "%s/System/Library/%s", sdk, names[k]);
            framework_directories[k] = frameworks[k].data();
        }
        job->pp_options.fwdirs = framework_directories.data();
        job->pp_options.nfwdirs =
            static_cast<int>(framework_directories.size());
    }
    if (job->darwin && !job->rust &&
        (job->dependency_print_mode || job->depfile || job->show_includes)) {
        /* clang reads the SDK's SDKSettings.json, and it is the first
           dependency */
        static thread_local std::array<char, 4200> settings;

        snprintf(settings.data(), settings.size(), "%s/SDKSettings.json",
                 driver::darwin_sdk(job->sysroot, env));
        if (!port::path_access(settings.data(), port::ACCESS_EXISTS))
            job->depfile_first_input = settings.data();
        if (job->depfile_first_input && job->show_includes)
            dprintf(job->errfd, ". %s\n",
                    job->depfile_first_input); /* -H: clang's first line too */
        if (!job->dependency_print_mode && !job->depfile)
            job->depfile_first_input = nullptr;
    }
    (void)job->hosted;
    /* Windows (MinGW-w64), in clang's MinGW order: the compiler's headers, then the sysroot's
	   <triple>/include, <triple>/usr/include (if it exists) and include; no sysroot: only the
	   compiler's.  The compiler's are vcc's own (VCC_INCDIR's freestanding/ and x86/: what the
	   sysroot leaves to the compiler), never clang's resource directory
	   unless -resource-dir names one (then DIR/include, as clang); -nobuiltininc drops them.
	   None of them is an extern "C" directory. */
    if (job->target_windows && !job->no_standard_includes) {
        char (*win)[4200] = job->sysroot_directories;

        if (job->no_builtin_includes)
            ;
        else if (job->resource_dir) {
            snprintf(win[3], sizeof(win[3]), "%s/include", job->resource_dir);
            ADD(win[3]);
        } else {
            ADD(own_headers_part("freestanding", win[3]));
            /* (arm64's own, arm_neon.h and the rest, are at the top) */
            if (job->target_x64)
                ADD(own_headers_part("x86", win[4]));
            else
                ADD(own_headers());
        }
        if (job->target_msvc) {
            /* cl's: INCLUDE (set by vcvars), else the installed Visual Studio and Windows SDK (the registry) */
            static thread_local port::MsvcPaths found;
            static thread_local char *list;
            const char *include = driver::environment_get(env, "INCLUDE");

            if (include && *include) {
                free(list);
                list = strdup(include);
                for (char *at = list, *end = nullptr; at; at = end) {
                    if ((end = strchr(at, ';')))
                        *end++ = 0;
                    if (*at)
                        ADD(at);
                }
            } else {
                size_t n = port::msvc_include_directories(found);

                for (size_t k = 0; k < n; k++)
                    ADD(found[k].data());
            }
        } else if (job->sysroot && *job->sysroot) {
            snprintf(win[0], sizeof(win[0]), "%s/x86_64-w64-mingw32/include",
                     job->sysroot);
            snprintf(win[1], sizeof(win[1]),
                     "%s/x86_64-w64-mingw32/usr/include", job->sysroot);
            snprintf(win[2], sizeof(win[2]), "%s/include", job->sysroot);
            ADD(win[0]);
            if (!port::path_access(win[1], port::ACCESS_EXISTS))
                ADD(win[1]);
            ADD(win[2]);
        }
    }
#ifdef VCC_RESDIR
    /* WebAssembly, as emcc's clang: Emscripten's own additions to musl, which
       emcc names on the command line and libc++ needs, libc++, clang's
       resource headers, then the C library's */
    else if (job->target_wasm && !job->no_standard_includes) {
        auto *system = job->sysroot_directories;
        const char *sysroot = "";

        if (job->sysroot)
            sysroot = job->sysroot;
        if (*sysroot && job->target_wasm_os == driver::WasmOsEmscripten) {
            snprintf(system[3], sizeof(system[3]), "%s/include/compat",
                     sysroot);
            ADD(system[3]);
        }
        if (*sysroot && job->cxx && !job->no_standard_cxx_includes) {
            snprintf(system[0], sizeof(system[0]), "%s/include/c++/v1",
                     sysroot);
            ADD(system[0]);
        }
        ADD(VCC_RESDIR);
        if (*sysroot) {
            const char *os = "";
            if (job->target_wasm_os == driver::WasmOsEmscripten)
                os = "emscripten";
            else if (job->target_wasm_os == driver::WasmOsWasi)
                os = "wasi";
            job->pp_options.xc0 = job->search_count;
            if (*os) {
                snprintf(system[1], sizeof(system[1]), "%s/include/wasm%d-%s",
                         sysroot, job->target_wasm, os);
                ADD(system[1]);
            }
            snprintf(system[2], sizeof(system[2]), "%s/include", sysroot);
            ADD(system[2]);
            job->pp_options.xc1 = job->search_count;
        }
    }
    /* hosted Linux, or a Linux target whose headers a --sysroot has: clang's resource headers, then glibc's
       (multiarch first) */
    else if ((job->hosted ||
              (job->target_linux_gnu && job->sysroot && *job->sysroot)) &&
             !job->darwin && !job->no_standard_includes) {
        auto *system = job->sysroot_directories;
        const char *sysroot = "";

        if (job->sysroot)
            sysroot = job->sysroot;
        if (job->cxx && job->cxx_libcxx && !job->no_standard_cxx_includes) {
            /* clang++ -stdlib=libc++: <llvm>/bin/../include/c++/v1 first, spelled as clang does */
            static thread_local char cxxdir[512];
            const char *r = VCC_RESDIR, *e = strstr(r, "/lib/clang/");

            if (e &&
                snprintf(cxxdir, sizeof cxxdir, "%.*s/bin/../include/c++/v1",
                         static_cast<int>(e - r),
                         r) < static_cast<int>(sizeof cxxdir))
                ADD(cxxdir);
        } else if (job->cxx && !job->no_standard_cxx_includes) {
            /* clang++'s default, libstdc++: the GCC installation's headers, before the resource directory */
            static thread_local LibstdcxxDirectories gnu;

            gnu = libstdcxx_directories(sysroot, job->target_x64);
            for (size_t k = 0; k < gnu.count; k++)
                ADD(gnu.path[k].data());
        }
        const char *resource = VCC_RESDIR;
        if (installed_headers().resource[0])
            resource = installed_headers().resource.data();
        ADD(resource);
        snprintf(system[0], sizeof(system[0]), "%s/usr/local/include", sysroot);
        ADD(system[0]);
        job->pp_options.xc0 =
            job->search_count; /* clang: extern "C" system directories (" 3 4" in line markers) */
        const char *multiarch = "aarch64-linux-gnu";
        if (job->target_x64)
            multiarch = "x86_64-linux-gnu";
        snprintf(system[1], sizeof(system[1]), "%s/usr/include/%s", sysroot,
                 multiarch);
        ADD(system[1]);
        snprintf(system[2], sizeof(system[2]), "%s/usr/include", sysroot);
        ADD(system[2]);
        job->pp_options.xc1 = job->search_count;
    }
#endif
    for (int k = 0; k < job->after_count; k++)
        ADD(job->after_directories[k]);
    job->pp_options.dirs = job->search_directories;
    job->pp_options.ndirs = job->search_count;
    job->pp_options.edirs = job->embed_directories,
    job->pp_options.nedirs = job->embed_count;
#undef ADD
}

} // namespace driver

} // extern "C++"
