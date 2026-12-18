/*
 * The vlink-bad suite: corrupt ELF objects and archives fail cleanly (src/test/vlink-bad).
 * Each file is one input of vlink, run in process (ld::ld_main): the "good" ones link without
 * a word, every other must fail with an "error:" line.  A crash takes this process down, so the
 * suite is meant for the ASan build as well (vtest-asan runs it under ASan+UBSan).  The inputs
 * are the generator's (a good aarch64, x86-64 and CREL object, one field of each corrupted).
 */
#include "collect.h"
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
    for (const char *extension : {".o", ".a"}) {
        char **names = nullptr;
        int n = directory_names(dir, extension, &names);
        for (int i = 0; i < n; i++) {
            char *stem = text_dup(names[i]);
            Case &c = case_add(out, "vlink-bad", stem,
                               text_format("%s/%s", dir, names[i]), o, true);
            c.cwd = dir;
            for (char *q = c.id; *q; q++)
                if (*q == '.')
                    *q = '_';
            Array<char *> argv;
            argv.add() = text_dup("vlink");
            if (!strcmp(extension, ".a"))
                argv.add() = text_dup("--whole-archive");
            argv.add() = text_dup(names[i]);
            argv.add() = text_dup("-o");
            argv.add() = text_dup("@OBJECT@");
            Probe &p = probe_add(&c, argv.v, argv.n, nullptr);
            p.link = true;
            if (!strcmp(extension, ".o")) {
                /* vobjcopy -O binary and vnm must not crash on it either; a good object works */
                bool good = !strncmp(names[i], "good", 4);
                for (const char *tool : {"vobjcopy", "vnm"}) {
                    Array<char *> t;
                    t.add() = text_dup(tool);
                    if (!strcmp(tool, "vobjcopy")) {
                        t.add() = text_dup("-O");
                        t.add() = text_dup("binary");
                        t.add() = text_dup(names[i]);
                        t.add() = text_dup("@OBJECT@");
                    } else {
                        t.add() = text_dup(names[i]);
                    }
                    Probe &q = probe_add(&c, t.v, t.n, nullptr);
                    q.link = true;
                    if (good)
                        q.checks = check_exit_matches_errors;
                }
            }
            if (!strcmp(names[i], "good-ar-odd.a")) {
                /* (an odd-sized member first puts the object at an odd offset: no check but that it does not crash) */
            } else if (!strncmp(names[i], "good", 4)) {
                p.checks = check_silent;
            } else {
                p.checks = check_refused;
                p.error_contains = text_dup("error:");
            }
        }
    }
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
