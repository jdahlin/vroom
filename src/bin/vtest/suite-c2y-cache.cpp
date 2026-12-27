/*
 * The c2y-cache suite: C23 and C2y extension diagnostics stay distinct across the shared-header caches
 * (src/test/c2y-cache).  One process compiles, in sequence, four jobs of one standard and then c23 and c2y
 * alternately four times, all including the same shared.h (a _Complex increment, a case range): the c23
 * jobs must report the diagnostic lines of c23.stderr (a replayed header does not repeat the include stack) (the extension is an error under -pedantic-errors), the c2y jobs c2y.stderr
 * (nothing).  The caches choose their mode once per process: the test list runs the suite plain and with
 * VCC_DR=1 VCC_DR_GAIN=0 (declaration replay).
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

void collect_c2y_cache(const Host &h, const Options &o, Collected *out)
{
    char *base = text_format("%s/src/test/c2y-cache", h.source_root);
    Collector collector;
    Test &test =
        collector.test("cache")
            .parametrize("kind", {"complex", "range"})
            .parametrize("target", {"x86_64-linux-gnu", "aarch64-linux-gnu"})
            .parametrize("first", {"c23", "c2y"})
            .source(text_format("%s/{kind}/c23.c", base));
    /* the first standard four times, then both alternately four times */
    const std::array<const char *, 2> alternating = {"c23", "c2y"};
    for (size_t i = 0; i < 12; i++) {
        const char *standard = "{first}";
        if (i >= 4)
            standard = alternating[(i - 4) % 2];
        test.probe(
            {.argv = {"v++", "-fsyntax-only", "--target={target}",
                      text_format("-std=%s", standard), "-pedantic-errors",
                      text_format("%s.c", standard)},
             .format = ProbeFormat::DiagnosticLines,
             .expectation = text_format("%s/{kind}/%s.stderr", base, standard),
             .checks = check_exit_matches_errors});
    }
    collector_cases("c2y-cache", collector, h, o, out);
}

Suite c2y_cache_suite = {.name = "c2y-cache",
                         .covers = "src/frontend/pp src/test/c2y-cache",
                         .about = "C23/C2y extension diagnostics across the "
                                  "shared caches (src/test/c2y-cache)",
                         .collect = collect_c2y_cache,
                         .snapshot = true};
SuiteRegistration c2y_cache_registration(&c2y_cache_suite);

} // namespace

} // namespace vtest_suite
