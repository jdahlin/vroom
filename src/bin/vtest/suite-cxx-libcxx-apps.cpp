// The cxx-libcxx-apps suite: small programs using libc++ headers never crash v++.  Each program of
// src/test/libcxx-apps includes one std header and uses it; `v++ -x c++ -std=c++20 -c` compiles it
// against libc++ (no run) at -O0 for all, and -O1..-O3 for the ones in DEEP.  A refusal (an error with
// a reason, exit 1) or success passes; a signal, an abort or any other status fails.  For x86-64
// each shall compile, in C++20 and (at -O0) C++23 and the editions before that have its header: a refusal of what libc++'s headers write fails too.  LIBCXX_INC names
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

constexpr std::array<const char *, 3> earlier_editions = {
    "-std=c++17", "-std=c++14", "-std=c++11"};

/* how many of them, from the first on, have what `name` includes */
size_t earlier_editions_of(const char *name)
{
    for (const char *none :
         std::array<const char *, 3>{"format.cpp", "ranges.cpp", "span.cpp"})
        if (!strcmp(name, none))
            return 0;
    for (const char *one :
         std::array<const char *, 2>{"optional.cpp", "variant.cpp"})
        if (!strcmp(name, one))
            return 1;
    if (!strcmp(name, "memory.cpp"))
        return 2;
    return earlier_editions.size();
}

/* the status of `path` compiled at -O`level` in the edition `standard`, its
   messages in `err` */
int compile_app(const AppsContext &apps, const char *path, int index, int level,
                const char *standard, char **err)
{
    char *object = text_format("%s/apps-%d-%d.o", apps.scratch, index, level);
    common::vector<char *> args;
    for (const char *a : std::array<const char *, 5>{"-x", "c++", standard,
                                                     "-nostdinc++", "-isystem"})
        args.push_back(text_dup(a));
    args.push_back(apps.library);
    args.push_back(text_format("-O%d", level));
    args.push_back(text_dup("-c"));
    args.push_back(text_dup(path));
    args.push_back(text_dup("-o"));
    args.push_back(object);
    int status = compile_capture(apps.directory, args.data(),
                                 static_cast<int>(args.size()), err, nullptr);
    unlink(object);
    return status;
}

char *judge_apps(void *, const Instance &instance)
{
    const AppsContext &apps = instance.get(workspace);
    const char *name = instance.test;
    char *path = text_format("%s/%s", apps.directory, name);
    char *err = nullptr;
    int levels = 1;
    if (deep(name))
        levels = 4;
    /* (arm64's glibc has SVE vectors in <math.h>, which the C++ front end
       does not know: chrono.cpp is refused there) */
    const bool refusable = strcmp(suite_host.cpu, "x86_64") != 0;
    for (int level = 0; level < levels; level++) {
        int status =
            compile_app(apps, path, instance.index, level, "-std=c++20", &err);
        if (status != 0 && (status != 1 || !refusable))
            return text_format("-O%d: exit %d: %.300s", level, status, err);
    }
    if (refusable)
        return nullptr;
    int status = compile_app(apps, path, instance.index, 0, "-std=c++23", &err);
    if (status != 0)
        return text_format("-std=c++23: exit %d: %.300s", status, err);
    for (size_t i = 0; i < earlier_editions_of(name); i++) {
        const char *edition = earlier_editions[i];
        status = compile_app(apps, path, instance.index, 0, edition, &err);
        if (status != 0)
            return text_format("%s: exit %d: %.300s", edition, status, err);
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
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    for (char *file : files)
        collector.test(file).uses({workspace});
    return collector_run("cxx-libcxx-apps", collector, judge_apps, nullptr, o,
                         true);
}

Suite apps_suite = {.name = "cxx-libcxx-apps",
                    .covers = "src/test/libcxx-apps",
                    .about = "small programs using libc++ headers never crash "
                             "v++, and compile (src/test/libcxx-apps)",
                    .run = run_apps};
SuiteRegistration apps_registration(&apps_suite);

} // namespace

} // namespace vtest_suite
