/*
 * The dwarf suite: -g line tables (TODO.md DWARF), the old src/scripts/vcc-dwarf.py.  Every C file of
 * src/test/vcc and src/test/gcc-torture/execute that compiles alone is compiled with -g for
 * aarch64 and x86-64 Linux, and
 *   - the DWARF is well formed (object-check.cpp, in this process);
 *   - -g does not change the code: .text is the same as without it;
 *   - v++ -g -c is the object of assembling v++ -g -S's text (the line table from the text) with our
 *     assembler, in this process (the old harness had clang assemble it: vas-obj shows the two
 *     assemblers agree).
 *  */
#include "collect.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the sources that between them have every DWARF feature of every target (dwarf-corpus.inc: one "TARGET/LABEL/FILE" per line);
   --coverage FILE with -j 1 writes the list again, --full runs every source */
std::array corpus = std::to_array<const char *>({
#include "dwarf-corpus.inc"
    nullptr});

struct Features {
    std::array<uint64_t, 1 << 14> seen = {}; /* sorted */
    size_t seen_count = 0;
    bool added = false;
    uint64_t target_bit = 0;
};
thread_local Features features;
const char *coverage_file = nullptr; /* --coverage FILE */
Features totals;

void feature_note(uint64_t key)
{
    key ^= features.target_bit;
    uint64_t *base = totals.seen.data();
    uint64_t *at = std::lower_bound(base, base + totals.seen_count, key);
    if ((at == base + totals.seen_count || *at != key) &&
        totals.seen_count < totals.seen.size()) {
        memmove(at + 1, at,
                static_cast<size_t>(base + totals.seen_count - at) *
                    sizeof *at);
        *at = key;
        totals.seen_count++;
        features.added = true;
    }
}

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

bool dwarf_verify(const char *base, const char *name, char **detail)
{
    const char *plain = text_format("%s.obj", base);
    const char *debug = text_format("%s.alt.obj", base);
    const char *assembled = text_format("%s.third.obj", base);
    char *problem = nullptr;
    const bool covering = coverage_file != nullptr;
    if (covering) {
        features.added = false;
        features.target_bit = 0;
        if (strstr(name, "x86_64"))
            features.target_bit = 1ULL << 62;
        dwarf_feature_hook = feature_note;
    }
    bool well_formed = dwarf_object_check(debug, &problem);
    dwarf_feature_hook = nullptr;
    if (covering && features.added) {
        if (FILE *f = fopen(coverage_file, "ab")) {
            fprintf(f, "    \"%s\",\n", name);
            fclose(f);
        }
    }
    if (!well_formed) {
        *detail = text_format("the DWARF is malformed: %s", problem);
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
        const char *key = text_format("%s/%s/%s", target, label, names[i]);
        bool wanted = !corpus[0] || o.full || o.coverage;
        for (size_t k = 0; corpus[k] && !wanted; k++)
            wanted = !strcmp(corpus[k], key);
        if (!wanted)
            continue;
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
            if (step == 3) {
                p.verify = dwarf_verify;
                p.render_argument = const_cast<char *>(key);
            }
        }
    }
}

void collect_dwarf(const Host &h, const Options &o, Collected *out)
{
    for (const char *target : {"aarch64-linux-gnu", "x86_64-linux-gnu"}) {
        collect_directory(h, o, out, target, "vcc",
                          text_format("%s/src/test/vcc", h.source_root));
        collect_directory(
            h, o, out, target, "gcc-torture",
            text_format("%s/src/test/gcc-torture/execute", h.source_root));
    }
    coverage_file = o.coverage;
    if (const char *list =
            o.coverage) { /* (the list is appended to as objects are verified) */
        if (FILE *f = fopen(list, "wb"))
            fclose(f);
    }
}

Suite dwarf_suite = {
    .name = "dwarf",
    .covers = "src/arch/a64 src/codegen src/test/gcc-torture/execute "
              "src/test/rt/include src/test/vcc",
    .about = "-g line tables: the in-process DWARF check, .text unchanged, "
             "-c = assembling -S",
    .collect = collect_dwarf,
    .snapshot = true};
SuiteRegistration dwarf_registration(&dwarf_suite);

} // namespace

} // namespace vtest_suite
