/*
 * The tcc suite: tcc's tests2 (src/test/tcc-tests2, NNN_name.c), built for and run on this host.
 * tcc ships NAME.expect as plain standard output (exit 0); where vcc's honest output differs
 * (addresses, clang's formatting of unspecified output) NAME.vcc.expect, in vtest's format, wins.
 * skip.tsv lists the tests that test tcc itself (-b, -dt, other targets, several files ...).
 */
#include "collect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool tcc_test_name(const char *file)
{
    size_t digits = 0;
    while (file[digits] >= '0' && file[digits] <= '9')
        digits++;
    return digits && file[digits] == '_' && !strchr(file, '+');
}

void collect_tcc(const Host &h, const Options &o, Collected *out)
{
    Array<SkipEntry> table;
    char *dir = text_format("%s/src/test/tcc-tests2", h.source_root);
    char *skip = text_format("%s/skip.tsv", dir);
    skip_table_read(skip, &table);
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    for (int i = 0; i < n; i++) {
        if (!tcc_test_name(names[i]))
            continue;
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        char *path = text_format("%s/%s", dir, names[i]);
        Array<char *> flags;
        if (!strncmp(stem, "76_dollars", 10))
            flags.add() = text_dup("-fdollars-in-identifiers");
        Case *c =
            table_case_add(h, o, out, table, "tcc", stem, path, flags, true);
        if (c) {
            char *own = text_format("%s/%s.vcc.expect", dir, stem);
            if (file_exists(own)) {
                expectation_read(own, &c->expect);
            }
            free(c->expect_path);
            c->expect_path = own;
        }
        free(path);
        free(stem);
    }
}

Suite tcc_suite = {.name = "tcc",
                   .covers = "src/codegen src/frontend/c src/test/tcc-tests2",
                   .about = "tcc's tests2 (src/test/tcc-tests2)",
                   .collect = collect_tcc,
                   .native_c = true};
SuiteRegistration tcc_registration(&tcc_suite);

} // namespace

} // namespace vtest_suite
