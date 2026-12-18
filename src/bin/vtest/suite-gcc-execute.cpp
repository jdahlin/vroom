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
#include "gcc-directives.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void one_execute(const Host &h, const Options &o, Collected *out,
                 Array<SkipEntry> &table, const char *root, const char *kind,
                 const char *file)
{
    char *stem = text_dup(file);
    stem[strlen(stem) - 2] = 0;
    char *name = text_format("%s/%s", kind, stem);
    char *path = text_format("%s/%s/%s", root, kind, file);
    bool builtins = !strcmp(kind, "builtins");
    if (builtins && strcmp(o.level, "-O0")) {
        case_drop(out, name,
                  "optimized builtins require GCC-specific pass controls");
        return;
    }
    char *script = text_format("%s/%s/%s.x", root, kind, stem);
    Array<char *> legacy;
    bool present = false;
    if (const char *why =
            dg_legacy_options(script, o.level + 2, &legacy, &present)) {
        case_drop(out, name, why);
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
        case_drop(out, name, why);
        return;
    }
    const SkipEntry *skip = skip_find(table, name);
    if (skip && !strcmp(skip->verb, "drop")) {
        case_drop(out, name, skip->why);
        return;
    }
    Array<char *> flags;
    flags.add() = text_dup("-std=gnu17");
    flags.add() = text_dup("-fno-pie");
    Array<char *> defaults;
    if (legacy.n)
        defaults = legacy;
    else if (builtins)
        defaults.add() = text_dup("-fno-inline-functions");
    else
        defaults.add() = text_dup("-fno-inline");
    if (dg_replaces_default_options(source))
        defaults.n = 0;
    for (int i = 0; i < defaults.n; i++)
        flags.add() = defaults[i];
    for (int i = 0; i < conf.flags.n; i++)
        flags.add() = conf.flags[i];
    Array<char *> companions;
    if (builtins) {
        char *lib = text_format("%s-lib.c", stem);
        char *main_source = text_format("%s/%s/lib/main.c", root, kind);
        companions.add() = lib;
        companions.add() = main_source;
    }
    Case &c = native_case_add(h, o, out, "gcc-execute", name, path, flags, true,
                              false, &companions);
    char *own =
        text_format("%s/src/test/gcc-execute/%s.expect", h.source_root, name);
    free(c.expect_path);
    c.expect_path = own;
    free(c.expect.output);
    expectation_read(own, &c.expect);
    if (skip)
        c.xfail = text_dup(skip->why);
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
    Array<SkipEntry> table;
    char *skip = text_format("%s/src/test/gcc-execute/skip.tsv", h.source_root);
    skip_table_read(skip, &table);
    static constexpr std::array<const char *, 2> kinds = {"ieee", "builtins"};
    for (const char *kind : kinds) {
        char *dir = text_format("%s/%s", root, kind);
        char **names = nullptr;
        int n = directory_names(dir, ".c", &names);
        for (int i = 0; i < n; i++) {
            size_t l = strlen(names[i]);
            if (l > 6 && !strcmp(names[i] + l - 6, "-lib.c"))
                continue;
            one_execute(h, o, out, table, root, kind, names[i]);
        }
    }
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
