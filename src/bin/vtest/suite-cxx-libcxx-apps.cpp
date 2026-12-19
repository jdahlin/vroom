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

/* the fixture: the programs' directory, the libc++ headers and the scratch directory */
struct AppsContext {
    char *directory = nullptr;
    char *scratch = nullptr;
    char *library = nullptr;
};

Host suite_host;
Options suite_options;
FixtureRef<AppsContext> workspace;

const char *workspace_up(FixtureFrame &, AppsContext &c)
{
    c.directory =
        text_format("%s/src/test/libcxx-apps", suite_host.source_root);
    const char *lib = getenv("LIBCXX_INC");
    c.library = text_dup("/usr/lib/llvm-23/include/c++/v1");
    if (lib && *lib)
        c.library = text_dup(lib);
    struct stat st = {};
    if (stat(c.library, &st))
        return "needs libc++ headers (LIBCXX_INC)";
    char *scratch = text_format("%s/build", suite_host.source_root);
    if (suite_options.out_directory)
        scratch = text_dup(suite_options.out_directory);
    c.scratch = text_format("%s/cxx-libcxx-apps", scratch);
    if (!port::tree_make(c.scratch))
        return "cannot make the scratch directory";
    return nullptr;
}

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

char *judge_apps(void *, const Instance &instance)
{
    const AppsContext &apps = instance.get(workspace);
    const char *name = instance.test;
    int index = instance.index;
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
    suite_host = h;
    suite_options = o;
    /* (without the libc++ headers the suite does not run: said once, here, as before) */
    const char *lib = getenv("LIBCXX_INC");
    char *library = text_dup("/usr/lib/llvm-23/include/c++/v1");
    if (lib && *lib)
        library = text_dup(lib);
    struct stat st = {};
    if (stat(library, &st)) {
        fprintf(
            stderr,
            "cxx-libcxx-apps: needs libc++ headers (none in %s, LIBCXX_INC)\n",
            library);
        return 2;
    }
    Collector collector;
    workspace = collector.fixtures().add<AppsContext, workspace_up>(
        "workspace", FixtureSuite);
    char *directory = text_format("%s/src/test/libcxx-apps", h.source_root);
    const std::array<const char *, 1> suffixes = {".cpp"};
    Array<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    for (char *file : files)
        collector.test(file).uses({workspace});
    return collector_run("cxx-libcxx-apps", collector, judge_apps, nullptr, o,
                         true);
}

Suite apps_suite = {.name = "cxx-libcxx-apps",
                    .covers = "src/test/libcxx-apps",
                    .about = "small programs using libc++ headers never crash "
                             "v++ (src/test/libcxx-apps)",
                    .run = run_apps};
SuiteRegistration apps_registration(&apps_suite);

} // namespace

} // namespace vtest_suite
