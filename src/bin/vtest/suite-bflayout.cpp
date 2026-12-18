/*
 * The bflayout suite: record layouts with bit-fields (src/test/bflayout): generated structs and unions
 * (bf.c, bfms.c with ms_struct and gcc_struct records, bf32ms.c for LLP64) and, for each target,
 * the size, alignment and member offsets v++ --vcc-layout-checks claims (NAME.expect).  The claims
 * were checked by clang -fsyntax-only for the same targets when they were made (the generator was
 * src/scripts/vcc-bflayout.py: random structs, a seed); a change that moves a layout shows as a diff.
 */
#include "collect.h"
#include "collector.h"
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
    Collector collector;
    for (const Target &t : targets) {
        Test &test = collector.test(t.name)
                         .source(text_format("%s/%s", dir, t.source))
                         .expectation(text_format("%s/%s.expect", dir, t.name));
        std::array<const char *, 12> argv = {"v++"};
        size_t n = 1;
        char *flags = text_dup(t.flags);
        char *rest = flags;
        for (char *w = nullptr; (w = strsep(&rest, " "));)
            argv[n++] = w;
        argv[n++] = "--vcc-layout-checks";
        argv[n++] = "-o";
        argv[n++] = "@OBJECT@";
        argv[n++] = t.source;
        test.probe({.argv = {},
                    .format = ProbeFormat::OutputFile,
                    .output_file = "@OBJECT@"});
        for (size_t i = 0; i < n; i++)
            test.probe_argument(argv[i]);
    }
    collector_cases("bflayout", collector, h, o, out);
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
