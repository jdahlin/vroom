/*
 * The cfi suite: unwind tables (-fasynchronous-unwind-tables, TODO.md CFI), the old
 * src/scripts/vcc-cfi.py.  Every C file of src/test/vcc and src/test/gcc-torture/execute is compiled for
 * aarch64 Linux without and with the tables (a file that does not compile alone is dropped):
 *   - .text is byte for byte the same (but for far_branch_file);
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

/*
 * The tables come from the assembler, so the function is printed as text, where every conditional
 * branch of a function that may pass 1 MB is the inverted branch over a b (arch/a64/codegen/func.cpp,
 * needs_far_branches); the object writer relaxes only the ones out of reach.  Both are right, and
 * .text differs: this file's tables are checked, its .text is not compared.
 */
constexpr const char *far_branch_file = "branch_far.c";

bool cfi_tables_verify(const char *base, const char *, char **detail)
{
    char *problem = nullptr;
    if (!cfi_object_check(text_format("%s.alt.obj", base), &problem)) {
        *detail = problem;
        return false;
    }
    return true;
}

bool cfi_verify(const char *base, const char *name, char **detail)
{
    const char *plain = text_format("%s.obj", base);
    const char *tabled = text_format("%s.alt.obj", base);
    char *before = elf_section_digest(plain, ".text");
    char *after = elf_section_digest(tabled, ".text");
    if (!before || !after || strcmp(before, after)) {
        *detail = text_dup("unwind tables change .text");
        return false;
    }
    return cfi_tables_verify(base, name, detail);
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
        auto *verify = cfi_verify;
        if (!strcmp(names[i], far_branch_file))
            verify = cfi_tables_verify;
        test.probe({.argv = {"v++", "--target=aarch64-linux-gnu", "-w",
                             "-ffreestanding", "-I", include,
                             "-fasynchronous-unwind-tables", "-c", names[i],
                             "-o", "@ALT_OBJECT@"},
                    .expectation = "",
                    .verify = verify});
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
