/*
 * The cxx-prefix suite: -fcxx-prefix=P (the front end stops after P, before the main file, and the
 * rest is analysed against that state) against -include P: for every program of src/test/cxx/run, with
 * P the C headers of the test runtime (src/test/cxx/prefix/system-headers.h), the same exit status,
 * diagnostics and object, byte for byte.  And src/test/cxx/prefix's NAME.cpp on NAME.h: each compiles
 * the same both ways, silently (the stop must not change what its headers declare).
 */
#include "collect.h"
#include "collector.h"
#include "directive.h"
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the two compiles of a case: -include PREFIX and -fcxx-prefix=PREFIX, whose objects must be the same */
void pair_add(Test &test, const common::vector<char *> &flags, const char *path,
              const char *prefix, unsigned extra_checks)
{
    test.probe(
        {.argv = {},
         .expectation = "",
         .checks = check_same_as_alternative | extra_checks,
         .compare_as_elf =
             true}); /* (x86-64's constant-pool labels are numbered by symbol index) */
    for (char *f : flags) {
        test.probe_argument(f);
        test.alternative_argument(f);
    }
    test.probe_argument("-include");
    test.probe_argument(prefix);
    test.alternative_argument(text_format("-fcxx-prefix=%s", prefix));
    for (const char *a : {"-c", path, "-o"}) {
        test.probe_argument(a);
        test.alternative_argument(a);
    }
    test.probe_argument("@OBJECT@");
    test.alternative_argument("@ALT_OBJECT@");
}

void collect_cxx_prefix(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/cxx/run", h.source_root);
    char *prefix =
        text_format("%s/src/test/cxx/prefix/system-headers.h", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        DirectiveSpec spec;
        char *directive_error = nullptr;
        if (!directives_parse(source, path, &spec, &directive_error)) {
            fprintf(stderr, "vtest: collection error: %s\n", directive_error);
            exit(2);
        }
        /* a case per parametrize row, each compiled with that row's flags */
        for (int row = 0; row < std::max(spec.rows(), 1); row++) {
            common::vector<char *> own;
            directive_words(source, "cxx-run-flags", &own);
            directive_words(source, "cxx-run-vflags", &own);
            directive_row_flags(spec, row, &own);
            bool hosted = false;
            bool sema2 = false;
            for (int k = 0; k < std::ssize(own); k++) {
                hosted |= !strcmp(own[k], "-fexceptions");
                sema2 |= !strcmp(own[k], "-fsema2");
            }
            /* sema2 refuses -fcxx-prefix: it analyses one translation unit
               from its first token (doc/PLAN-sema2.md) */
            if (sema2) {
                collector.drop(
                    text_format("%s: -fsema2 has no prefix yet", names[i]));
                continue;
            }
            Test &test = collector
                             .test(text_format("%s%s", names[i],
                                               directive_row_suffix(spec, row)))
                             .source(path)
                             .directory(h.source_root);
            common::vector<char *> flags;
            flags.push_back(text_dup("v++"));
            common::vector<char *> common;
            cxx_run_flags(h, o, hosted, &common);
            for (int k = 0; k < std::ssize(common); k++)
                flags.push_back(common[k]);
            flags.push_back(text_dup("-O1"));
            /* (the analysis that has prefixes, on both sides) */
            flags.push_back(text_dup("-fno-sema2"));
            for (int k = 0; k < std::ssize(own); k++)
                flags.push_back(own[k]);
            pair_add(test, flags, path, prefix, 0);
        }
        free(source);
    }
    char *cases = text_format("%s/src/test/cxx/prefix", h.source_root);
    n = directory_names(cases, ".cpp", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", cases, names[i]);
        char *header = text_dup(path);
        strcpy(header + strlen(header) - 3, "h");
        Test &test = collector.test(text_format("case-%s", names[i]))
                         .source(path)
                         .directory(h.source_root);
        common::vector<char *> flags;
        flags.push_back(text_dup("v++"));
        common::vector<char *> common;
        cxx_run_flags(h, o, false, &common);
        for (int k = 0; k < std::ssize(common); k++)
            flags.push_back(common[k]);
        pair_add(test, flags, path, header, check_exit_matches_errors);
    }
    collector_cases("cxx-prefix", collector, h, o, out);
}

Suite cxx_prefix_suite = {
    .name = "cxx-prefix",
    .covers = "src/frontend/cplusplus src/test/cxx/prefix src/test/cxx/run",
    .about = "-fcxx-prefix= against -include over "
             "src/test/cxx/run: status, diagnostics, object",
    .collect = collect_cxx_prefix,
    .snapshot = true};
SuiteRegistration cxx_prefix_registration(&cxx_prefix_suite);

} // namespace

} // namespace vtest_suite
