/*
 * The dwarf suite: -g line tables (TODO.md DWARF), the old bench/vcc-dwarf.py.  Every C file of
 * src/test/vcc and src/test/gcc-torture/execute that compiles alone is compiled with -g for
 * aarch64 and x86-64 Linux, and
 *   - llvm-dwarfdump --verify accepts the object;
 *   - -g does not change the code: .text is the same as without it;
 *   - v++ -g -c is the object of assembling v++ -g -S's text (the line table from the text) with our
 *     assembler, in this process (the old harness had clang assemble it: vas-obj shows the two
 *     assemblers agree).
 * The suite needs llvm-dwarfdump (collection drops it without).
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

char *dwarfdump_command = nullptr;

bool files_equal(const char *a, const char *b)
{
    size_t n = 0;
    size_t m = 0;
    char *first = file_text(a, &n);
    char *second = file_text(b, &m);
    bool same = first && second && n == m && !memcmp(first, second, n);
    free(first);
    free(second);
    return same;
}

bool dwarf_verify(const char *base, const char *, char **detail)
{
    const char *plain = text_format("%s.obj", base);
    const char *debug = text_format("%s.alt.obj", base);
    const char *assembled = text_format("%s.third.obj", base);
    char *verify = command_output(
        text_format("%s --verify '%s' 2>&1 || echo 'verify failed'",
                    dwarfdump_command, debug));
    if (!verify || strstr(verify, "verify failed")) {
        *detail = text_format("dwarfdump --verify: %s", verify);
        return false;
    }
    char *before = elf_section_digest(plain, ".text");
    char *after = elf_section_digest(debug, ".text");
    if (!before || !after || strcmp(before, after)) {
        *detail = text_dup("-g changes .text");
        return false;
    }
    if (!files_equal(debug, assembled)) {
        *detail = text_dup(
            "v++ -g -c differs from the assembler's object of v++ -g -S");
        return false;
    }
    return true;
}

void collect_directory(const Host &h, const Options &o, Collected *out,
                       const char *target, const char *label,
                       const char *directory)
{
    char **names = nullptr;
    int n = directory_names(directory, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        Case &c = case_add(out, "dwarf",
                           text_format("%s/%s/%s", target, label, names[i]),
                           path, o, true);
        c.cwd = text_dup(directory);
        for (char *q = c.id; *q; q++)
            if (*q == '/' || *q == '.')
                *q = '_';
        char *include = text_format("%s/src/test/rt/include", h.source_root);
        char *triple = text_format("--target=%s", target);
        /* the four compiles; @OBJECT@ without -g, @ALT_OBJECT@ with it, @ASSEMBLY@ its -S text, @THIRD_OBJECT@ that assembled */
        const std::array<const char *, 3> head = {"v++", "-w",
                                                  "-ffreestanding"};
        for (int step = 0; step < 4; step++) {
            Array<char *> argv;
            for (const char *a : head)
                argv.add() = text_dup(a);
            argv.add() = triple;
            argv.add() = text_dup("-I");
            argv.add() = include;
            if (step == 3) {
                argv.add() = text_dup("-c");
                argv.add() = text_dup("@ASSEMBLY@");
                argv.add() = text_dup("-o");
                argv.add() = text_dup("@THIRD_OBJECT@");
            } else {
                if (step)
                    argv.add() = text_dup("-g");
                argv.add() = text_dup(choose_text(step == 2, "-S", "-c"));
                argv.add() = text_dup(names[i]);
                argv.add() = text_dup("-o");
                if (step == 0)
                    argv.add() = text_dup("@OBJECT@");
                if (step == 1)
                    argv.add() = text_dup("@ALT_OBJECT@");
                if (step == 2)
                    argv.add() = text_dup("@ASSEMBLY@");
            }
            Probe &p = probe_add(&c, argv.v, argv.n, nullptr);
            if (step == 0)
                p.skip_if_fails = true;
            if (step == 3)
                p.verify = dwarf_verify;
        }
    }
}

void collect_dwarf(const Host &h, const Options &o, Collected *out)
{
    dwarfdump_command = tool_path("llvm-dwarfdump");
    if (!dwarfdump_command)
        return;
    for (const char *target : {"aarch64-linux-gnu", "x86_64-linux-gnu"}) {
        collect_directory(h, o, out, target, "vcc",
                          text_format("%s/src/test/vcc", h.source_root));
        collect_directory(
            h, o, out, target, "gcc-torture",
            text_format("%s/src/test/gcc-torture/execute", h.source_root));
    }
}

Suite dwarf_suite = {.name = "dwarf",
                     .about =
                         "-g line tables: dwarfdump --verify, .text unchanged, "
                         "-c = assembling -S (needs llvm-dwarfdump)",
                     .collect = collect_dwarf,
                     .snapshot = true};
SuiteRegistration dwarf_registration(&dwarf_suite);

} // namespace

} // namespace vtest_suite
