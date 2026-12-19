/*
 * The vlink-bad suite: corrupt ELF objects and archives fail cleanly (src/test/vlink-bad).
 * Each file is one input of vlink, run in process (ld::ld_main): the "good" ones link without
 * a word, every other must fail with an "error:" line.  A crash takes this process down, so the
 * suite is meant for the ASan build as well (vtest-asan runs it under ASan+UBSan).  The inputs
 * are the generator's (a good aarch64, x86-64 and CREL object, one field of each corrupted).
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

void collect_vlink_bad(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/vlink-bad", h.source_root);
    Collector collector;
    for (const char *extension : {".o", ".a"}) {
        char **names = nullptr;
        int n = directory_names(dir, extension, &names);
        for (int i = 0; i < n; i++) {
            char *stem = text_dup(names[i]);
            const bool archive = !strcmp(extension, ".a");
            const bool good = !strncmp(names[i], "good", 4);
            Test &test = collector.test(stem)
                             .source(text_format("%s/%s", dir, names[i]))
                             .directory(dir);
            /* the link, then (objects) vobjcopy -O binary and vnm, which must not crash either */
            unsigned link_checks = check_refused;
            const char *needle = "error:";
            if (!strcmp(names[i], "good-ar-odd.a")) {
                /* (an odd-sized member first puts the object at an odd offset: no check but that it does not crash) */
                link_checks = 0;
                needle = nullptr;
            } else if (good) {
                link_checks = check_silent;
                needle = nullptr;
            }
            if (archive)
                test.probe({.argv = {"vlink", "--whole-archive", names[i], "-o",
                                     "@OBJECT@"},
                            .expectation = "",
                            .checks = link_checks,
                            .link = true,
                            .error_contains = needle});
            else
                test.probe({.argv = {"vlink", names[i], "-o", "@OBJECT@"},
                            .expectation = "",
                            .checks = link_checks,
                            .link = true,
                            .error_contains = needle});
            if (!archive) {
                unsigned tool_checks = 0;
                if (good)
                    tool_checks = check_exit_matches_errors;
                test.probe(
                    {.argv = {"vobjcopy", "-O", "binary", names[i], "@OBJECT@"},
                     .expectation = "",
                     .checks = tool_checks,
                     .link = true});
                test.probe({.argv = {"vnm", names[i]},
                            .expectation = "",
                            .checks = tool_checks,
                            .link = true});
            }
        }
    }
    collector_cases("vlink-bad", collector, h, o, out);
}

Suite vlink_bad_suite = {.name = "vlink-bad",
                         .covers = "src/ld src/test/vlink-bad",
                         .about = "corrupt objects and archives: vlink fails "
                                  "cleanly (src/test/vlink-bad)",
                         .collect = collect_vlink_bad,
                         .snapshot = true};
SuiteRegistration vlink_bad_registration(&vlink_bad_suite);

} // namespace

} // namespace vtest_suite
