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

void collect_directory(const Host &h, const Options &o, Collected *out,
                       const char *label, const char *directory)
{
    char **names = nullptr;
    int n = directory_names(directory, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        Case &c = case_add(out, "cfi", text_format("%s/%s", label, names[i]),
                           path, o, true, false);
        c.cwd = text_dup(directory);
        for (char *q = c.id; *q; q++)
            if (*q == '/' || *q == '.')
                *q = '_';
        Array<char *> argv;
        for (const char *a : {"v++", "--target=aarch64-linux-gnu", "-w",
                              "-ffreestanding", "-I"})
            argv.add() = text_dup(a);
        argv.add() = text_format("%s/src/test/rt/include", h.source_root);
        Array<char *> tabled;
        for (int k = 0; k < argv.n; k++)
            tabled.add() = argv[k];
        tabled.add() = text_dup("-fasynchronous-unwind-tables");
        for (Array<char *> *list : {&argv, &tabled}) {
            list->add() = text_dup("-c");
            list->add() = text_dup(names[i]);
            list->add() = text_dup("-o");
        }
        argv.add() = text_dup("@OBJECT@");
        tabled.add() = text_dup("@ALT_OBJECT@");
        Probe &plain = probe_add(&c, argv.v, argv.n, nullptr);
        plain.skip_if_fails = true;
        Probe &with = probe_add(&c, tabled.v, tabled.n, nullptr);
        with.verify = cfi_verify;
    }
}

void collect_cfi(const Host &h, const Options &o, Collected *out)
{
    collect_directory(h, o, out, "vcc",
                      text_format("%s/src/test/vcc", h.source_root));
    collect_directory(
        h, o, out, "gcc-torture",
        text_format("%s/src/test/gcc-torture/execute", h.source_root));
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
