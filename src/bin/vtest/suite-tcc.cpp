/*
 * The tcc suite: tcc's tests2 (src/test/tcc-tests2, NNN_name.c), built for and run on this host.
 * tcc ships NAME.expect as plain standard output (exit 0); where vcc's honest output differs
 * (addresses, clang's formatting of unspecified output) NAME.vcc.expect, in vtest's format, wins.
 * A directive before the first line of a source (directive.h) says which test tcc itself (-b, -dt, other
 * targets, several files ...: skip) and what is known to fail (xfail).
 */
#include "collect.h"
#include "collector.h"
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
    char *dir = text_format("%s/src/test/tcc-tests2", h.source_root);
    Collector collector;
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    for (int i = 0; i < n; i++) {
        if (!tcc_test_name(names[i]))
            continue;
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        DirectiveSpec spec;
        const bool runs =
            source_directives(h, o, collector, stem, path, source, &spec);
        free(source);
        if (!runs)
            continue;
        char *expectation = text_format("%s/%s.vcc.expect", dir, stem);
        if (expect_arch) { /* NAME.vcc.wasm64.expect */
            char *own =
                text_format("%s/%s.vcc.%s.expect", dir, stem, expect_arch);
            if (file_exists(own))
                expectation = own;
        }
        Test &test =
            collector.test(stem).source(path).native({}, true).expectation(
                expectation);
        if (!strncmp(stem, "76_dollars", 10))
            test.native_flag("-fdollars-in-identifiers");
        test.xfail(spec, h, o);
    }
    collector_cases("tcc", collector, h, o, out);
}

Suite tcc_suite = {.name = "tcc",
                   .covers = "src/codegen src/frontend/c src/test/tcc-tests2",
                   .about = "tcc's tests2 (src/test/tcc-tests2)",
                   .collect = collect_tcc,
                   .native_c = true};
SuiteRegistration tcc_registration(&tcc_suite);

} // namespace

} // namespace vtest_suite
