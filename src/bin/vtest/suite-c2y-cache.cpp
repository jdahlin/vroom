/*
 * The c2y-cache suite: C23 and C2y extension diagnostics stay distinct across the shared-header caches
 * (src/test/c2y-cache).  One process compiles, in sequence, four jobs of one standard and then c23 and c2y
 * alternately four times, all including the same shared.h (a _Complex increment, a case range): the c23
 * jobs must report the diagnostic lines of c23.stderr (a replayed header does not repeat the include stack) (the extension is an error under -pedantic-errors), the c2y jobs c2y.stderr
 * (nothing).  The caches choose their mode once per process: ctest runs the suite plain and with
 * VCC_DR=1 VCC_DR_GAIN=0 (declaration replay).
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

void collect_c2y_cache(const Host &h, const Options &o, Collected *out)
{
    const std::array<const char *, 2> kinds = {"complex", "range"};
    const std::array<const char *, 2> targets = {"x86_64-linux-gnu",
                                                 "aarch64-linux-gnu"};
    const std::array<const char *, 2> standards = {"c23", "c2y"};
    for (const char *kind : kinds)
        for (const char *target : targets)
            for (const char *first : standards) {
                char *dir = text_format("%s/src/test/c2y-cache/%s",
                                        h.source_root, kind);
                char *name = text_format("%s-%s-%s-first", kind, target, first);
                char *path = text_format("%s/c23.c", dir);
                Case &c = case_add(out, "c2y-cache", name, path, o, true);
                Array<const char *> order;
                for (int i = 0; i < 4; i++)
                    order.add() = first;
                for (int i = 0; i < 4; i++) {
                    order.add() = "c23";
                    order.add() = "c2y";
                }
                for (int i = 0; i < order.n; i++) {
                    const std::array<const char *, 6> argv = {
                        "v++",      "-fsyntax-only", "-pedantic-errors",
                        "--target", "-std",          "src"};
                    Array<char *> args;
                    args.add() = text_dup(argv[0]);
                    args.add() = text_dup(argv[1]);
                    args.add() = text_format("--target=%s", target);
                    args.add() = text_format("-std=%s", order[i]);
                    args.add() = text_dup(argv[2]);
                    args.add() = text_format("%s.c", order[i]);
                    char *expect = text_format("%s/%s.stderr", dir, order[i]);
                    Probe &p = probe_add(&c, args.v, args.n, expect);
                    p.checks = check_exit_matches_errors;
                    p.format = ProbeFormat::DiagnosticLines;
                }
            }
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
