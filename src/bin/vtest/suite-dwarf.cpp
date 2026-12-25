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
#include "collector.h"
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

void collect_directory(const Host &h, const Options &o, Collector &collector,
                       const char *target, const char *label,
                       const char *directory, const char *suffix,
                       const char *level)
{
    char **names = nullptr;
    int n = directory_names(directory, suffix, &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        const char *key = text_format("%s/%s/%s", target, label, names[i]);
        bool wanted = !corpus[0] || o.full || o.coverage;
        for (size_t k = 0; corpus[k] && !wanted; k++)
            wanted = !strcmp(corpus[k], key);
        if (!wanted)
            continue;
        Test &test =
            collector
                .test(text_format("%s/%s/%s%s", target, label, names[i], level))
                .source(path)
                .directory(directory);
        const char *include =
            text_format("%s/src/test/rt/include", h.source_root);
        /* (C, as before, at the driver's default level: -O0) */
        const char *level_option = "-O0";
        if (*level)
            level_option = level + 1;
        const char *triple = text_format("--target=%s", target);
        /* the four compiles; @OBJECT@ without -g, @ALT_OBJECT@ with it, @ASSEMBLY@ its -S text, @THIRD_OBJECT@ that assembled */
        test.probe(
            {.argv = {"v++", "-w", "-ffreestanding", level_option, triple, "-I",
                      include, "-c", names[i], "-o", "@OBJECT@"},
             .expectation = "",
             .skip_if_fails = true});
        test.probe(
            {.argv = {"v++", "-w", "-ffreestanding", level_option, triple, "-I",
                      include, "-g", "-c", names[i], "-o", "@ALT_OBJECT@"},
             .expectation = ""});
        test.probe(
            {.argv = {"v++", "-w", "-ffreestanding", level_option, triple, "-I",
                      include, "-g", "-S", names[i], "-o", "@ASSEMBLY@"},
             .expectation = ""});
        test.probe(
            {.argv = {"v++", "-w", "-ffreestanding", level_option, triple, "-I",
                      include, "-c", "@ASSEMBLY@", "-o", "@THIRD_OBJECT@"},
             .expectation = "",
             .render_argument = key,
             .verify = dwarf_verify});
    }
}

void collect_dwarf(const Host &h, const Options &o, Collected *out)
{
    Collector collector;
    for (const char *target : {"aarch64-linux-gnu", "x86_64-linux-gnu"}) {
        collect_directory(h, o, collector, target, "vcc",
                          text_format("%s/src/test/vcc", h.source_root), ".c",
                          "");
        collect_directory(
            h, o, collector, target, "gcc-torture",
            text_format("%s/src/test/gcc-torture/execute", h.source_root), ".c",
            "");
        for (const char *level : {" -O0", " -O1", " -O2"})
            collect_directory(h, o, collector, target, "cxx",
                              text_format("%s/src/test/cxx/run", h.source_root),
                              ".cpp", level);
    }
    collector_cases("dwarf", collector, h, o, out);
    coverage_file = o.coverage;
    if (const char *list =
            o.coverage) { /* (the list is appended to as objects are verified) */
        if (FILE *f = fopen(list, "wb"))
            fclose(f);
    }
}

Suite dwarf_suite = {
    .name = "dwarf",
    .covers = "src/arch/a64 src/codegen src/test/cxx/run "
              "src/test/gcc-torture/execute src/test/rt/include src/test/vcc",
    .about = "-g line tables: the in-process DWARF check, .text unchanged, "
             "-c = assembling -S",
    .collect = collect_dwarf,
    .snapshot = true};
SuiteRegistration dwarf_registration(&dwarf_suite);

} // namespace

} // namespace vtest_suite
