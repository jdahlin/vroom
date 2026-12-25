/*
 * gcc-execute: gcc.c-torture/execute/ieee and builtins (work/testsuites/gcc, fetched by
 * src/scripts/fetch-testsuites.sh gcc; not collected without it), built for and run on this host.
 * Each test must exit 0 and print what src/test/gcc-execute/NAME.expect says (none: nothing).
 * ieee runs with -fno-inline, builtins with -fno-inline-functions, each builtin with its -lib.c and
 * lib/main.c.  A NAME.x script (legacy DejaGnu) may replace those flags; one this reader does
 * not understand drops the test.  Optimized builtins configurations need GCC's pass controls: at
 * -O1 and up the builtins are not collected.  skip.tsv lists what clang, the oracle that made it,
 * could not build or run.
 */
#include "collect.h"
#include "collector.h"
#include "gcc-directives.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void one_execute(const Host &h, const Options &o, Collector &collector,
                 common::vector<SkipEntry> &table, const char *root,
                 const char *kind, const char *file)
{
    char *stem = text_dup(file);
    stem[strlen(stem) - 2] = 0;
    char *name = text_format("%s/%s", kind, stem);
    char *path = text_format("%s/%s/%s", root, kind, file);
    bool builtins = !strcmp(kind, "builtins");
    if (builtins && strcmp(o.level, "-O0")) {
        collector.drop(text_format(
            "%s: optimized builtins require GCC-specific pass controls", name));
        return;
    }
    char *script = text_format("%s/%s/%s.x", root, kind, stem);
    common::vector<char *> legacy;
    bool present = false;
    if (const char *why =
            dg_legacy_options(script, o.level + 2, &legacy, &present)) {
        collector.drop(text_format("%s: %s", name, why));
        return;
    }
    size_t length = 0;
    char *source = file_text(path, &length);
    DgConfiguration conf;
    dg_configure(source, true, &conf, "run");
    if (!conf.action || strcmp(conf.action, "run")) {
        const char *why = conf.reason;
        if (!why)
            why = "unsupported dg-do action";
        collector.drop(text_format("%s: %s", name, why));
        return;
    }
    const SkipEntry *skip = skip_find(table, name);
    if (skip && !strcmp(skip->verb, "drop")) {
        collector.drop(text_format("%s: %s", name, skip->why));
        return;
    }
    common::vector<char *> flags;
    flags.push_back(text_dup("-std=gnu17"));
    flags.push_back(text_dup("-fno-pie"));
    common::vector<char *> defaults;
    if (!legacy.empty())
        defaults = legacy;
    else if (builtins)
        defaults.push_back(text_dup("-fno-inline-functions"));
    else
        defaults.push_back(text_dup("-fno-inline"));
    if (dg_replaces_default_options(source))
        defaults.clear();
    for (int i = 0; i < std::ssize(defaults); i++)
        flags.push_back(defaults[i]);
    for (int i = 0; i < std::ssize(conf.flags); i++)
        flags.push_back(conf.flags[i]);
    Test &test =
        collector.test(name)
            .source(path)
            .native({})
            .native_hosted()
            .expectation(text_format("%s/src/test/gcc-execute/%s.expect",
                                     h.source_root, name));
    for (char *flag : flags)
        test.native_flag(flag);
    if (builtins) {
        test.native_companion(text_format("%s-lib.c", stem));
        test.native_companion(text_format("%s/%s/lib/main.c", root, kind));
    }
    if (skip)
        test.xfail(skip->why);
}

void collect_execute(const Host &h, const Options &o, Collected *out)
{
    char *work = work_directory(h);
    char *root = text_format(
        "%s/testsuites/gcc/gcc/testsuite/gcc.c-torture/execute", work);
    if (!file_exists(root)) {
        case_drop(
            out, "gcc-execute",
            "needs work/testsuites/gcc (src/scripts/fetch-testsuites.sh gcc)");
        return;
    }
    common::vector<SkipEntry> table;
    char *skip = text_format("%s/src/test/gcc-execute/skip.tsv", h.source_root);
    skip_table_read(skip, &table);
    Collector collector;
    static constexpr std::array<const char *, 2> kinds = {"ieee", "builtins"};
    for (const char *kind : kinds) {
        char *dir = text_format("%s/%s", root, kind);
        char **names = nullptr;
        int n = directory_names(dir, ".c", &names);
        for (int i = 0; i < n; i++) {
            size_t l = strlen(names[i]);
            if (l > 6 && !strcmp(names[i] + l - 6, "-lib.c"))
                continue;
            one_execute(h, o, collector, table, root, kind, names[i]);
        }
    }
    collector_cases("gcc-execute", collector, h, o, out);
}

Suite execute_suite = {
    .name = "gcc-execute",
    .covers = "src/test/gcc-execute",
    .about =
        "GCC's gcc.c-torture/execute ieee and builtins (work/testsuites/gcc)",
    .collect = collect_execute,
    .native_c = true};
SuiteRegistration execute_registration(&execute_suite);

} // namespace

} // namespace vtest_suite
