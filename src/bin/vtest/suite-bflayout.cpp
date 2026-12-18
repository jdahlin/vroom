/*
 * The bflayout suite: record layouts with bit-fields (src/test/bflayout): generated structs and unions
 * (bf.c, bfms.c with ms_struct and gcc_struct records, bf32ms.c for LLP64) and, for each target,
 * the size, alignment and member offsets v++ --vcc-layout-checks claims (NAME.expect).  The claims
 * were checked by clang -fsyntax-only for the same targets when they were made (the generator was
 * src/scripts/vcc-bflayout.py: random structs, a seed); a change that moves a layout shows as a diff.
 */
#include "collect.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Target {
    const char *name;   /* the expectation's name */
    const char *source; /* the generated records */
    const char *flags;  /* --target= and more, space apart */
};

void collect_bflayout(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/bflayout", h.source_root);
    const std::array<Target, 6> targets = {{
        {.name = "aarch64-linux-gnu",
         .source = "bf.c",
         .flags = "--target=aarch64-linux-gnu"},
        {.name = "arm64-apple-darwin",
         .source = "bf.c",
         .flags = "--target=arm64-apple-darwin"},
        {.name = "x86_64-linux-gnu",
         .source = "bfms.c",
         .flags = "--target=x86_64-linux-gnu"},
        {.name = "x86_64-linux-gnu-mms-bitfields",
         .source = "bfms.c",
         .flags = "--target=x86_64-linux-gnu -mms-bitfields"},
        {.name = "x86_64-w64-mingw32",
         .source = "bf32ms.c",
         .flags = "--target=x86_64-w64-mingw32"},
        {.name = "x86_64-w64-mingw32-mno-ms-bitfields",
         .source = "bf32ms.c",
         .flags = "--target=x86_64-w64-mingw32 -mno-ms-bitfields"},
    }};
    for (const Target &t : targets) {
        char *path = text_format("%s/%s", dir, t.source);
        Case &c = case_add(out, "bflayout", t.name, path, o, true);
        c.expect_path = text_format("%s/%s.expect", dir, t.name);
        Array<char *> argv;
        argv.add() = text_dup("v++");
        char *flags = text_dup(t.flags);
        char *rest = flags;
        for (char *w = nullptr; (w = strsep(&rest, " "));)
            argv.add() = text_dup(w);
        argv.add() = text_dup("--vcc-layout-checks");
        argv.add() = text_dup("-o");
        argv.add() = text_dup("@OBJECT@");
        argv.add() = text_dup(t.source);
        Probe &p = probe_add(&c, argv.v, argv.n, c.expect_path);
        p.format = ProbeFormat::OutputFile;
        p.output_file = text_dup("@OBJECT@");
    }
    free(dir);
}

Suite bflayout_suite = {.name = "bflayout",
                        .covers = "src/test/bflayout",
                        .about = "bit-field record layouts, the claims of "
                                 "--vcc-layout-checks (src/test/bflayout)",
                        .collect = collect_bflayout,
                        .snapshot = true};
SuiteRegistration bflayout_registration(&bflayout_suite);

} // namespace

} // namespace vtest_suite
