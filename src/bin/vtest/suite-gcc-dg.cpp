/*
 * gcc-dg: GCC's gcc.dg run tests and gcc.dg/torture C files (work/testsuites/gcc, fetched by
 * src/scripts/fetch-testsuites.sh gcc: the suite is not collected without it), built for and run on this
 * host.  The dg- directives are read by gcc-directives.cpp; what it does not understand is dropped
 * with its reason.  A dg-do run test must exit 0 (its output is not checked).  The torture files
 * run in the configuration of -O L (-O3: GCC's 3-loop options); skip.tsv (src/test/gcc-dg) lists
 * what clang, the oracle that made it, could not build or run (drop) and known vcc gaps (xfail).
 *
 * gcc-torture-execute: gcc.c-torture/execute/ieee and builtins, the same way; ieee runs with
 * -fno-inline, builtins with -fno-inline-functions, each builtin with its -lib.c and main.c.
 */
#include "collect.h"
#include "collector.h"
#include "gcc-directives.h"
#include <array>
#include <host/posix.h>
#include "port/glob.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

const char *absent_reason =
    "needs work/testsuites/gcc (src/scripts/fetch-testsuites.sh gcc)";

void level_extras(const Options &o, bool torture, common::vector<char *> *flags)
{
    if (!torture || strcmp(o.level, "-O3"))
        return;
    static constexpr std::array<const char *, 5> loop = {
        "-fomit-frame-pointer", "-funroll-loops", "-fpeel-loops", "-ftracer",
        "-finline-functions"};
    for (const char *f : loop)
        flags->push_back(text_dup(f));
}

bool has_loop(const char *source)
{
    bool found = false;
    const char *line = source;
    while (*line && !found) {
        const char *end = strchr(line, '\n');
        char *copy = nullptr;
        if (end)
            copy = text_format("%.*s", static_cast<int>(end - line), line);
        else
            copy = text_dup(line);
        found = port::glob_match("*for*(*", copy) ||
                port::glob_match("*while*(*", copy);
        free(copy);
        if (!end)
            break;
        line = end + 1;
    }
    return found;
}

void one_test(const Host &h, const Options &o, Collector &collector,
              common::vector<SkipEntry> &table, const char *suite,
              const char *root, const char *relative, bool torture)
{
    char *name = text_dup(relative);
    name[strlen(name) - 2] = 0;
    char *path = text_format("%s/%s", root, relative);
    size_t length = 0;
    char *source = file_text(path, &length);
    DgConfiguration conf;
    dg_configure(source, torture, &conf);
    if (!conf.action) {
        collector.drop(text_format("%s: %s", name, conf.reason));
        return;
    }
    if (torture && !strcmp(o.level, "-O3") && !has_loop(source)) {
        collector.drop(text_format("%s: upstream omits the loop configuration "
                                   "for a source without loops",
                                   name));
        return;
    }
    const SkipEntry *skip = skip_find(table, name);
    if (skip && !strcmp(skip->verb, "drop")) {
        collector.drop(text_format("%s: %s", name, skip->why));
        return;
    }
    common::vector<char *> companions;
    char *dir = text_dup(path);
    *strrchr(dir, '/') = 0;
    for (int i = 0; i < std::ssize(conf.companions); i++) {
        const char *c = conf.companions[i];
        size_t n = strlen(c);
        if (n < 2 || strcmp(c + n - 2, ".c")) {
            collector.drop(text_format("%s: non-C companion source", name));
            return;
        }
        companions.push_back(text_dup(c));
    }
    common::vector<char *> flags;
    flags.push_back(text_dup("-std=gnu23"));
    level_extras(o, torture, &flags);
    for (int i = 0; i < std::ssize(conf.flags); i++)
        flags.push_back(conf.flags[i]);
    Test &test = collector.test(name)
                     .source(path)
                     .native({})
                     .native_hosted()
                     .native_strict()
                     .output_free();
    for (char *flag : flags)
        test.native_flag(flag);
    for (char *companion : companions)
        test.native_companion(companion);
    if (!strcmp(conf.action, "compile") || !strcmp(conf.action, "assemble"))
        test.compile_only();
    if (!strcmp(conf.action, "link"))
        test.link_only();
    if (skip)
        test.xfail(skip->why);
}

void collect_dg(const Host &h, const Options &o, Collected *out)
{
    char *work = work_directory(h);
    char *root = text_format("%s/testsuites/gcc/gcc/testsuite/gcc.dg", work);
    if (!file_exists(root)) {
        case_drop(out, "gcc-dg", absent_reason);
        return;
    }
    common::vector<SkipEntry> table;
    char *skip = text_format("%s/src/test/gcc-dg/skip.tsv", h.source_root);
    skip_table_read(skip, &table);
    Collector collector;
    char **names = nullptr;
    int n = directory_names(root, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", root, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        /* only the run tests: { dg-do run */
        bool run = false;
        for (const char *at = source; !run && (at = strchr(at, '{')); at++) {
            const char *p = at + 1;
            while (*p == ' ' || *p == '\t')
                p++;
            if (!strncmp(p, "dg-do", 5) && (p[5] == ' ' || p[5] == '\t')) {
                p += 5;
                while (*p == ' ' || *p == '\t')
                    p++;
                run = !strncmp(p, "run", 3) &&
                      !(p[3] == '_' || (p[3] >= 'a' && p[3] <= 'z') ||
                        (p[3] >= '0' && p[3] <= '9'));
            }
        }
        if (run)
            one_test(h, o, collector, table, "gcc-dg", root, names[i], false);
    }
    char *torture = text_format("%s/torture", root);
    n = directory_names(torture, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *relative = text_format("torture/%s", names[i]);
        one_test(h, o, collector, table, "gcc-dg", root, relative, true);
    }
    collector_cases("gcc-dg", collector, h, o, out);
}

Suite dg_suite = {
    .name = "gcc-dg",
    .covers = "src/test/gcc-dg",
    .about = "GCC's gcc.dg run tests and gcc.dg/torture (work/testsuites/gcc)",
    .collect = collect_dg,
    .native_c = true};
SuiteRegistration dg_registration(&dg_suite);

} // namespace

} // namespace vtest_suite
