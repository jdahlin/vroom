/*
 * The dwarf suite: -g line tables, the old src/scripts/vcc-dwarf.py.  Every C file of
 * src/test/vcc and src/test/gcc-torture/execute that compiles alone is compiled with -g for
 * aarch64 and x86-64 Linux, and
 *   - the DWARF is well formed (object-check.cpp, in this process), also with -ffunction-sections;
 *   - -g does not change the code: .text is the same as without it;
 *   - v++ -g -c is the object of assembling v++ -g -S's text (the line table from the text) with our
 *     assembler, in this process (the old harness had clang assemble it: vas-obj shows the two
 *     assemblers agree).
 * For WebAssembly of both widths, the programs of wasm_corpus: the second and the third (the
 * debug-info suite has llvm-dwarfdump verify that target's DWARF).
 *  */
#include "collect.h"
#include "collector.h"
#include "common/leb128.h"
#include "dwarf-corpus.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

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

/* behind a test's name: each function in a section of its own */
constexpr const char *sections_suffix = " -ffunction-sections";

/* programs whose code a line-table row between two instructions once changed */
constexpr auto wasm_corpus = std::to_array<const char *>({
    "vcc/inline_constants.c",
    "vcc/unroll_branches_leb128.c",
    "cxx/abi.class-types-primary-virtual-base-destructors.cpp",
    "cxx/abi.mangle-inline-namespace-constraint.cpp",
    "cxx/builtin-assume-constant.cpp",
});

struct Bytes {
    const uint8_t *data = nullptr;
    size_t size = 0;
};

/* the code section of a WebAssembly object; none: no data */
Bytes wasm_code(const char *path)
{
    constexpr size_t header_bytes = 8;
    constexpr uint8_t code_section = 10;
    size_t size = 0;
    const char *file = file_text(path, &size);

    if (!file || size < header_bytes)
        return {};
    const auto *at =
        static_cast<const uint8_t *>(static_cast<const void *>(file));
    const uint8_t *end = at + size;
    at += header_bytes;
    while (at < end) {
        const uint8_t id = *at++;
        uint64_t length = 0;
        if (!common::leb128_unsigned_load(&at, end, &length) ||
            length > static_cast<uint64_t>(end - at))
            return {};
        if (id == code_section)
            return {.data = at, .size = static_cast<size_t>(length)};
        at += length;
    }
    return {};
}

bool wasm_verify(const char *base, const char *, char **detail)
{
    const char *debug = text_format("%s.alt.obj", base);
    const Bytes before = wasm_code(text_format("%s.obj", base));
    const Bytes after = wasm_code(debug);

    if (!before.data || !after.data || before.size != after.size ||
        memcmp(before.data, after.data, before.size) != 0) {
        *detail = text_dup("-g changes the code");
        return false;
    }
    if (!files_equal(debug, text_format("%s.third.obj", base))) {
        *detail = text_dup(
            "v++ -g -c differs from the assembler's object of v++ -g -S");
        return false;
    }
    return true;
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
    const bool is_wasm = !strncmp(target, "wasm", 4);
    bool (*verify)(const char *, const char *, char **) = dwarf_verify;
    if (is_wasm)
        verify = wasm_verify;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        const char *key = text_format("%s/%s/%s", target, label, names[i]);
        /* the corpus (dwarf-corpus.h) unless --full or --coverage, which writes its rows again */
        bool wanted = o.full || o.coverage;
        for (size_t k = 0; k < dwarf_corpus.size() && !wanted; k++)
            wanted = !strcmp(dwarf_corpus[k], key);
        for (const char *name : wasm_corpus)
            wanted |=
                is_wasm && !strcmp(name, text_format("%s/%s", label, names[i]));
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
        const char *sections = "-fno-function-sections";
        if (strstr(level, sections_suffix)) {
            level_option = "-O0";
            sections = sections_suffix + 1;
        }
        /* the four compiles; @OBJECT@ without -g, @ALT_OBJECT@ with it, @ASSEMBLY@ its -S text, @THIRD_OBJECT@ that assembled */
        test.probe(
            {.argv = {"v++", "-w", "-ffreestanding", level_option, sections,
                      triple, "-I", include, "-c", names[i], "-o", "@OBJECT@"},
             .expectation = "",
             .skip_if_fails = true});
        test.probe({.argv = {"v++", "-w", "-ffreestanding", level_option,
                             sections, triple, "-I", include, "-g", "-c",
                             names[i], "-o", "@ALT_OBJECT@"},
                    .expectation = ""});
        test.probe({.argv = {"v++", "-w", "-ffreestanding", level_option,
                             sections, triple, "-I", include, "-g", "-S",
                             names[i], "-o", "@ASSEMBLY@"},
                    .expectation = ""});
        test.probe({.argv = {"v++", "-w", "-ffreestanding", level_option,
                             sections, triple, "-I", include, "-c",
                             "@ASSEMBLY@", "-o", "@THIRD_OBJECT@"},
                    .expectation = "",
                    .render_argument = key,
                    .verify = verify});
    }
}

void collect_dwarf(const Host &h, const Options &o, Collected *out)
{
    Collector collector;
    for (const char *target : {"aarch64-linux-gnu", "x86_64-linux-gnu"}) {
        collect_directory(h, o, collector, target, "vcc",
                          text_format("%s/src/test/vcc", h.source_root), ".c",
                          "");
        collect_directory(h, o, collector, target, "vcc",
                          text_format("%s/src/test/vcc", h.source_root), ".c",
                          sections_suffix);
        collect_directory(
            h, o, collector, target, "gcc-torture",
            text_format("%s/src/test/gcc-torture/execute", h.source_root), ".c",
            "");
        for (const char *level : {" -O0", " -O1", " -O2"})
            collect_directory(h, o, collector, target, "cxx",
                              text_format("%s/src/test/cxx/run", h.source_root),
                              ".cpp", level);
    }
    /* (not of --coverage, whose rows are of ELF objects) */
    for (const char *target :
         {"wasm32-unknown-emscripten", "wasm64-unknown-emscripten"})
        for (const char *level : {" -O0", " -O2"}) {
            if (o.coverage)
                break;
            collect_directory(h, o, collector, target, "vcc",
                              text_format("%s/src/test/vcc", h.source_root),
                              ".c", level);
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
