/*
 * The ldconst suite: long double constants and folds, bit for bit (src/test/ldconst): ld.c has
 * generated long double literals and folded expressions as initializers of global arrays; for
 * aarch64 (binary128) and x86-64 Linux (x87: the 10 value bytes of each 16) the bytes of the
 * arrays in the object are NAME.expect's, which were clang's when they were made (the
 * generator and the clang comparison were src/scripts/vcc-ldconst.py).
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

void collect_ldconst(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/ldconst", h.source_root);
    char *path = text_format("%s/ld.c", dir);
    const std::array<const char *, 2> targets = {"aarch64-linux-gnu",
                                                 "x86_64-linux-gnu"};
    for (const char *target : targets) {
        Case &c = case_add(out, "ldconst", target, path, o, true);
        c.expect_path = text_format("%s/%s.expect", dir, target);
        const std::array<const char *, 7> argv = {
            "v++", "--target", target, "-c", "ld.c", "-o", "@OBJECT@"};
        Array<char *> args;
        for (const char *a : argv) {
            if (!strcmp(a, "--target"))
                continue;
            if (a == target)
                args.add() = text_format("--target=%s", a);
            else
                args.add() = text_dup(a);
        }
        Probe &p = probe_add(&c, args.v, args.n, c.expect_path);
        p.format = ProbeFormat::ElfData;
        p.output_file = text_dup("@OBJECT@");
        p.mask_x87_padding = !strncmp(target, "x86_64", 6);
    }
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
