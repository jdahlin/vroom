/*
 * The cfi suite: unwind tables (-fasynchronous-unwind-tables, TODO.md CFI), the old
 * src/scripts/vcc-cfi.py.  Every C file of src/test/vcc and src/test/gcc-torture/execute is compiled for
 * aarch64 Linux without and with the tables (a file that does not compile alone is dropped):
 *   - .text is byte for byte the same;
 *   - .eh_frame parses (object-check.cpp, in this process: no LLVM tool), with one FDE per function
 *     symbol, each covering that function exactly;
 *   - a function with a frame ends at CFA = W29 + 16, W30 at CFA-8, W29 at CFA-16.
 */
#include "collect.h"
#include "collector.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool cfi_verify(const char *base, const char *, char **detail)
{
    const char *plain = text_format("%s.obj", base);
    const char *tabled = text_format("%s.alt.obj", base);
    char *before = elf_section_digest(plain, ".text");
    char *after = elf_section_digest(tabled, ".text");
    if (!before || !after || strcmp(before, after)) {
        *detail = text_dup("unwind tables change .text");
        return false;
    }
    char *problem = nullptr;
    if (!cfi_object_check(tabled, &problem)) {
        *detail = problem;
        return false;
    }
    return true;
}

void collect_directory(const Host &h, Collector &collector, const char *label,
                       const char *directory)
{
    char **names = nullptr;
    int n = directory_names(directory, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        Test &test = collector.test(text_format("%s/%s", label, names[i]))
                         .source(path)
                         .directory(directory);
        const char *include =
            text_format("%s/src/test/rt/include", h.source_root);
        test.probe({.argv = {"v++", "--target=aarch64-linux-gnu", "-w",
                             "-ffreestanding", "-I", include, "-c", names[i],
                             "-o", "@OBJECT@"},
                    .expectation = "",
                    .skip_if_fails = true});
        test.probe({.argv = {"v++", "--target=aarch64-linux-gnu", "-w",
                             "-ffreestanding", "-I", include,
                             "-fasynchronous-unwind-tables", "-c", names[i],
                             "-o", "@ALT_OBJECT@"},
                    .expectation = "",
                    .verify = cfi_verify});
    }
}

void collect_cfi(const Host &h, const Options &o, Collected *out)
{
    Collector collector;
    collect_directory(h, collector, "vcc",
                      text_format("%s/src/test/vcc", h.source_root));
    collect_directory(
        h, collector, "gcc-torture",
        text_format("%s/src/test/gcc-torture/execute", h.source_root));
    collector_cases("cfi", collector, h, o, out);
}

Suite cfi_suite = {
    .name = "cfi",
    .covers = "src/arch/a64 src/codegen src/test/gcc-torture/execute "
              "src/test/rt/include src/test/vcc",
    .about = "unwind tables: one FDE per function, .text unchanged, "
             "the frame record",
    .collect = collect_cfi,
    .snapshot = true};
SuiteRegistration cfi_registration(&cfi_suite);

} // namespace

} // namespace vtest_suite
