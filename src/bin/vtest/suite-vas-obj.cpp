/*
 * The vas-obj suite: whole-object parity of the assembler with clang -c on small .s files
 * (src/test/vas-obj).  Each NAME.s is assembled in process for its target (x86-*.s: x86-64 ELF,
 * win64-*.s: x86_64-w64-mingw32 COFF, the rest: arm64 ELF); NAME.s.object holds clang's object's
 * SHA-256 and size, or `failed` and the FILE:LINE of the errors clang reported (the assembler
 * must fail at the same lines).  `# vas-obj-flags:` lines of the source are clang's target features.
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

void collect_vas_obj(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/vas-obj", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".s", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        Case &c = case_add(out, "vas-obj", names[i], path, o, true);
        for (char *p = c.id; *p; p++)
            if (*p == '.')
                *p = '_';
        const char *target = "--target=aarch64-linux-gnu";
        if (!strncmp(names[i], "x86-", 4))
            target = "--target=x86_64-linux-gnu";
        if (!strncmp(names[i], "win64-", 6))
            target = "--target=x86_64-w64-mingw32";
        const std::array<const char *, 6> argv = {"vpp",    target, "-c",
                                                  names[i], "-o",   "@OBJECT@"};
        char *expect = text_format("%s.object", path);
        Probe &p =
            probe_add(&c, argv.data(), static_cast<int>(argv.size()), expect);
        p.format = ProbeFormat::Assembled;
        p.output_file = text_dup("@OBJECT@");
    }
    free(dir);
}

Suite vas_obj_suite = {
    .name = "vas-obj",
    .about =
        "assembler objects = clang's (SHA-256 checked in), src/test/vas-obj",
    .collect = collect_vas_obj,
    .snapshot = true};
SuiteRegistration vas_obj_registration(&vas_obj_suite);

} // namespace

} // namespace vtest_suite
