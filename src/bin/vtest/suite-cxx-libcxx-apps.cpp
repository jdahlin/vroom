// The cxx-libcxx-apps suite: small programs using libc++ headers never crash v++.  Each program of
// src/test/libcxx-apps includes one std header and uses it; `v++ -x c++ -std=c++20 -c` compiles it
// against libc++ (no run) at -O0 for all, and -O1..-O3 for the ones in DEEP.  A refusal (an error with
// a reason, exit 1) or success passes; a signal, an abort or any other status fails.  LIBCXX_INC names
// libc++'s headers (default /usr/lib/llvm-23/include/c++/v1); without them the suite fails.
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct AppsContext {
    char *directory = nullptr;
    char *scratch = nullptr;
    char *library = nullptr;
    CheckCases cases = {};
};

AppsContext apps;

bool deep(const char *name)
{
    bool found = false;
    for (const char *d : std::array<const char *, 5>{
             "vector.cpp", "string.cpp", "algorithm.cpp", "memory.cpp",
             "optional.cpp"})
        if (!strcmp(name, d))
            found = true;
    return found;
}

char *judge_apps(void *, int index)
{
    const char *name = apps.cases.names.v[index];
    char *path = text_format("%s/%s", apps.directory, name);
    int levels = 1;
    if (deep(name))
        levels = 4;
    for (int level = 0; level < levels; level++) {
        char *object =
            text_format("%s/apps-%d-%d.o", apps.scratch, index, level);
        Array<char *> args;
        for (const char *a : std::array<const char *, 5>{
                 "-x", "c++", "-std=c++20", "-nostdinc++", "-isystem"})
            args.add() = text_dup(a);
        args.add() = apps.library;
        args.add() = text_format("-O%d", level);
        args.add() = text_dup("-c");
        args.add() = path;
        args.add() = text_dup("-o");
        args.add() = object;
        char *err = nullptr;
        int status =
            compile_capture(apps.directory, args.v, args.n, &err, nullptr);
        unlink(object);
        if (status != 0 && status != 1)
            return text_format("-O%d: exit %d", level, status);
    }
    return nullptr;
}

int run_apps(const Host &h, const Options &o)
{
    apps.directory = text_format("%s/src/test/libcxx-apps", h.source_root);
    const char *lib = getenv("LIBCXX_INC");
    apps.library = text_dup("/usr/lib/llvm-23/include/c++/v1");
    if (lib && *lib)
        apps.library = text_dup(lib);
    struct stat st = {};
    if (stat(apps.library, &st)) {
        fprintf(
            stderr,
            "cxx-libcxx-apps: needs libc++ headers (none in %s, LIBCXX_INC)\n",
            apps.library);
        return 2;
    }
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    apps.scratch = text_format("%s/cxx-libcxx-apps", scratch);
    if (!port::tree_make(apps.scratch))
        return 1;
    const std::array<const char *, 1> suffixes = {".cpp"};
    files_below(apps.directory, suffixes.data(), 1, &apps.cases.names);
    apps.cases.suite = "cxx-libcxx-apps";
    apps.cases.judge = judge_apps;
    apps.cases.forked = true;
    return collector_run_cases(&apps.cases, o);
}

Suite apps_suite = {.name = "cxx-libcxx-apps",
                    .covers = "src/test/libcxx-apps",
                    .about = "small programs using libc++ headers never crash "
                             "v++ (src/test/libcxx-apps)",
                    .run = run_apps};
SuiteRegistration apps_registration(&apps_suite);

} // namespace

} // namespace vtest_suite
