/*
 * The ldconst suite: long double constants and folds, bit for bit (src/test/ldconst): ld.c has
 * generated long double literals and folded expressions as initializers of global arrays; for
 * aarch64 (binary128) and x86-64 Linux (x87: the 10 value bytes of each 16) the bytes of the
 * arrays in the object are NAME.expect's, which were clang's when they were made (the
 * generator and the clang comparison were src/scripts/vcc-ldconst.py).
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

void collect_ldconst(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/ldconst", h.source_root);
    Collector collector;
    const std::array<const char *, 2> targets = {"aarch64-linux-gnu",
                                                 "x86_64-linux-gnu"};
    for (const char *target : targets)
        collector.test(target)
            .source(text_format("%s/ld.c", dir))
            .expectation(text_format("%s/%s.expect", dir, target))
            .probe({.argv = {"v++", text_format("--target=%s", target), "-c",
                             "ld.c", "-o", "@OBJECT@"},
                    .format = ProbeFormat::ElfData,
                    .output_file = "@OBJECT@",
                    .mask_x87_padding = !strncmp(target, "x86_64", 6)});
    collector_cases("ldconst", collector, h, o, out);
    free(dir);
}

Suite ldconst_suite = {
    .name = "ldconst",
    .covers = "src/test/ldconst",
    .about = "long double literals and folds, bytes (src/test/ldconst)",
    .collect = collect_ldconst,
    .snapshot = true};
SuiteRegistration ldconst_registration(&ldconst_suite);

} // namespace

} // namespace vtest_suite
