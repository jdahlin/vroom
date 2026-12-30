/*
 * The vbuild-modules suite: builds whose graph a dyndep file completes, as CMake's do for C++ modules, and the
 * analysis of the imports that several sources begin with shared (src/bin/vbuild/share-imports.cpp,
 * doc/PLAN-modules.md MO5 and MO6).  A test is a directory of src/test/vbuild/modules: a build, and steps.sh, which
 * is run in a copy of it with two functions,
 *
 *   build ARGS   runs vbuild there and prints what it prints and its exit status
 *   how          prints how each compile of the last build went (its report): alone, shared, ...; after
 *                --verify-shared, `verified` says that the shared result is the command's own
 *
 * and must print what steps.expect holds (--bless writes it).
 */
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "port/tree.h"
#include "suite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

constexpr const char *functions =
    "build() {\n"
    "    echo \"== build $*\"\n"
    "    \"$VBUILD\" --quiet -d report=.report \"$@\" 2>&1\n"
    "    echo \"status $?\"\n"
    "}\n"
    "how() {\n"
    "    awk -F'\\t' '$1 == \"compile\" { print $2 \": \" $7 \" \" $6 }' "
    ".report | sort\n"
    "}\n";

struct Builds {
    const Options *options = nullptr;
    char *fixtures = nullptr, *scratch = nullptr, *vbuild = nullptr;
};
Builds builds;

char *judge_steps(void *, const Instance &instance)
{
    char *from = text_format("%s/%s", builds.fixtures, instance.test);
    char *directory = text_format("%s/%s", builds.scratch, instance.test);
    port::tree_remove(directory);
    if (!port::tree_copy(from, directory))
        return text_format("cannot copy %s to %s", from, directory);
    char *script = text_format("%s/.functions", directory);
    FILE *f = fopen(script, "w");
    if (!f)
        return text_format("cannot write %s", script);
    fputs(functions, f);
    fclose(f);
    char *got = command_output(
        text_format("cd '%s' && VBUILD='%s' sh -c '. ./.functions; . "
                    "./steps.sh' 2>&1",
                    directory, builds.vbuild));
    char *detail = nullptr;
    if (!got ||
        !snapshot_compare(*builds.options, text_format("%s/steps.expect", from),
                          got, &detail)) {
        if (!detail)
            detail = text_dup("the steps did not run");
        return detail;
    }
    return nullptr;
}

int run_vbuild_modules(const Host &h, const Options &o)
{
    builds.options = &o;
    builds.fixtures = text_format("%s/src/test/vbuild/modules", h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    builds.scratch = text_format("%s/vbuild-modules", scratch);
    if (!port::tree_make(builds.scratch)) {
        fprintf(stderr, "vtest: cannot make %s\n", builds.scratch);
        return 1;
    }
    builds.scratch = realpath(builds.scratch, nullptr);
    /* vbuild is built beside vtest (the target vbuild) */
    char *self = own_executable();
    if (!builds.scratch || !self)
        return 1;
    if (char *slash = strrchr(self, '/'))
        *slash = 0;
    builds.vbuild = text_format("%s/vbuild", self);
    if (!file_exists(builds.vbuild)) {
        fprintf(stderr,
                "vtest: vbuild-modules: no %s (build the target vbuild)\n",
                builds.vbuild);
        return 1;
    }
    Collector collector;
    char **names = nullptr;
    int n = directory_names(builds.fixtures, "", &names);
    for (int i = 0; i < n; i++)
        if (file_exists(
                text_format("%s/%s/steps.sh", builds.fixtures, names[i])) &&
            names[i][0] != '.')
            collector.test(names[i]);
    return collector_run("vbuild-modules", collector, judge_steps, nullptr, o);
}

Suite vbuild_modules_suite = {
    .name = "vbuild-modules",
    .covers = "src/bin/vbuild src/driver src/frontend/cplusplus "
              "src/test/vbuild/modules",
    .about = "vbuild's builds of C++ modules: dyndep files, imports analysed "
             "once for several files (src/test/vbuild/modules)",
    .run = run_vbuild_modules};
SuiteRegistration vbuild_modules_registration(&vbuild_modules_suite);

} // namespace

} // namespace vtest_suite
