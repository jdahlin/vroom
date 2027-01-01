// The asm-clang suite: v++ on the inline-asm tests of clang's own test suite (work/testsuites/llvm/clang/test,
// src/scripts/fetch-testsuites.sh llvm), one verdict per file against clang's.  A file is taken when it has a
// GNU asm statement `asm (` and its RUN line is for x86-64 or arm64 Linux (not the Microsoft `__asm` blocks, not
// other targets).  clang's verdict is read off the file (`expected-error` means it rejects); v++'s is
// -c's: accepted, rejected, or refused ("not implemented yet": the subclause and what is missing).
// src/test/asm-clang/DIR-NAME.expect holds the three lines; a file whose verdict changes is an error, and
// `--bless` writes the new one in the commit that moved it.  The refusals are the list of what inline asm
// still lacks: `grep -h refused src/test/asm-clang/*.expect | sort | uniq -c`.
#include "collect.h"
#include "collector.h"
#include "port/fd.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool identifier_char(char c)
{
    return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z');
}

/* the next word of text (letters, digits, '_') after spaces, or "" */
const char *word_after(const char *p, char *word, size_t size)
{
    while (*p == ' ' || *p == '\t' || *p == '\n')
        p++;
    size_t n = 0;
    while (identifier_char(*p) && n + 1 < size)
        word[n++] = *p++;
    word[n] = 0;
    return p;
}

/* a GNU asm statement: asm, __asm or __asm__, qualifiers, then '(' (or "goto") */
bool has_gnu_asm(const char *source)
{
    for (const char *p = strstr(source, "asm"); p; p = strstr(p + 3, "asm")) {
        const char *start = p;
        while (start > source && start[-1] == '_')
            start--;
        if (start > source && identifier_char(start[-1]))
            continue;
        const char *after = p + 3;
        while (*after == '_')
            after++;
        if (identifier_char(*after))
            continue;
        std::array<char, 32> word = {};
        const char *q = after;
        for (int k = 0; k < 4; k++) {
            const char *next = word_after(q, word.data(), word.size());
            if (!strcmp(word.data(), "volatile") ||
                !strcmp(word.data(), "__volatile__") ||
                !strcmp(word.data(), "__volatile") ||
                !strcmp(word.data(), "goto") || !strcmp(word.data(), "inline"))
                q = next;
            else
                break;
        }
        while (*q == ' ' || *q == '\t' || *q == '\n')
            q++;
        if (*q == '(')
            return true;
    }
    return false;
}

/* the first RUN line with a %clang_cc1 command, the lines it continues joined */
char *run_line(const char *source)
{
    for (const char *p = strstr(source, "RUN:"); p; p = strstr(p + 4, "RUN:")) {
        const char *eol = strchr(p, '\n');
        size_t n = strcspn(p + 4, "\n");
        char *line = text_format("%.*s", static_cast<int>(n), p + 4);
        if (strstr(line, "%clang_cc1")) {
            while (n && line[strlen(line) - 1] == '\\') {
                line[strlen(line) - 1] = ' ';
                if (!eol)
                    break;
                const char *next = strstr(eol, "RUN:");
                if (!next)
                    break;
                eol = strchr(next, '\n');
                size_t m = strcspn(next + 4, "\n");
                line =
                    text_format("%s%.*s", line, static_cast<int>(m), next + 4);
            }
            return line;
        }
    }
    return nullptr;
}

bool contains_word(const char *text, const char *word)
{
    return strstr(text, word) != nullptr;
}

/* the sorted source lines in a set, as "3 5 9" */
struct LineSet {
    std::array<int, 128> lines = {};
    int count = 0;
    void add(int line)
    {
        if (line < 1 || count == static_cast<int>(lines.size()))
            return;
        for (int i = 0; i < count; i++)
            if (lines[static_cast<size_t>(i)] == line)
                return;
        int at = count++;
        while (at > 0 && lines[static_cast<size_t>(at - 1)] > line) {
            lines[static_cast<size_t>(at)] = lines[static_cast<size_t>(at - 1)];
            at--;
        }
        lines[static_cast<size_t>(at)] = line;
    }
    char *text() const
    {
        char *t = text_dup("");
        for (int i = 0; i < count; i++)
            t = text_format("%s%s%d", t, choose_text(i != 0, " ", ""),
                            lines[static_cast<size_t>(i)]);
        return t;
    }
};

int line_of(const char *source, const char *at)
{
    int line = 1;
    for (const char *p = source; p < at; p++)
        if (*p == '\n')
            line++;
    return line;
}

/* an offset written after the marker: clang's `@+1`, `@-2`, `@12`; GCC's `.+1`, `.-1` */
int offset_after(const char *at, int line, bool gcc)
{
    if (gcc) {
        const char *eol = at + strcspn(at, "\n");
        for (const char *p = at; p + 2 < eol; p++)
            if (p[0] == '.' && (p[1] == '+' || p[1] == '-') && p[2] >= '0' &&
                p[2] <= '9')
                return line + atoi(p + 1);
        return line;
    }
    if (*at != '@')
        return line;
    if (at[1] == '+' || at[1] == '-')
        return line + atoi(at + 1);
    if (at[1] >= '0' && at[1] <= '9')
        return atoi(at + 1);
    return line;
}

/* the lines a test says its compiler reports an error at: GCC's dg-error, clang's PREFIX-error */
void expected_error_lines(const char *source, const char *marker, bool gcc,
                          LineSet *set)
{
    for (const char *at = strstr(source, marker); at;
         at = strstr(at + 1, marker)) {
        const char *after = at + strlen(marker);
        int line = line_of(source, at);
        set->add(offset_after(after, line, gcc));
    }
}

/* the lines of the `FILE:LINE:COL: error:` diagnostics of the file itself */
void error_lines_of(const char *err, const char *file, LineSet *set)
{
    const char *base = strrchr(file, '/');
    if (base)
        base++;
    else
        base = file;
    for (const char *p = err; p && *p; p = strchr(p, '\n')) {
        if (*p == '\n')
            p++;
        const char *colon = strstr(p, base);
        const char *eol = p + strcspn(p, "\n");
        if (!colon || colon >= eol)
            continue;
        colon += strlen(base);
        if (*colon != ':')
            continue;
        if (!strstr(colon, ": error:") || strstr(colon, ": error:") >= eol)
            continue;
        set->add(atoi(colon + 1));
    }
}

/* the lines of one verdict, from the compile's status and diagnostics */
char *asm_clang_render(const char *base, const char *path)
{
    size_t n = 0;
    char *source = file_text(path, &n);
    bool clang_rejects = false;
    LineSet expected;
    const bool gcc = strstr(path, "/gcc/testsuite/") != nullptr;
    if (gcc && source) {
        /* GCC's tests: a dg-error says the compiler rejects the file */
        clang_rejects = strstr(source, "dg-error") != nullptr;
        expected_error_lines(source, "dg-error", true, &expected);
    } else if (source) {
        /* the prefixes -verify=A,B selects (plain -verify: "expected"), and `not` before the command */
        char *run = run_line(source);
        const char *verify = nullptr;
        if (run)
            verify = strstr(run, "-verify");
        if (run && strstr(run, "not %clang_cc1"))
            clang_rejects = true;
        if (verify && verify[7] == '=') {
            /* (not strtok: the cases are judged on several threads) */
            const char *word = verify + 8;
            for (;;) {
                const size_t length = strcspn(word, ", \t\n");
                const char *marker =
                    text_format("%.*s-error", static_cast<int>(length), word);
                if (length && strstr(source, marker)) {
                    clang_rejects = true;
                    expected_error_lines(source, marker, false, &expected);
                }
                if (word[length] != ',')
                    break;
                word += length + 1;
            }
        } else if (strstr(source, "expected-error")) {
            clang_rejects = true;
            expected_error_lines(source, "expected-error", false, &expected);
        }
    }
    char *status_text = file_text(text_format("%s.p0.status", base), &n);
    if (!status_text)
        return text_dup("error: no compile status\n");
    int status = atoi(status_text);
    char *err = file_text(text_format("%s.p0.err", base), &n);
    const char *vcc = "accept";
    char *detail = nullptr;
    bool refused = false;
    if (status) {
        vcc = "reject";
        const char *e = nullptr;
        if (err)
            e = strstr(err, "error: ");
        if (e) {
            e += 7;
            size_t length = strcspn(e, "\n");
            length = std::min<size_t>(length, 150);
            detail = text_format("%.*s", static_cast<int>(length), e);
            refused =
                strstr(detail, "not implemented yet") ||
                strstr(detail, "VIR: ") ||
                strstr(detail, "not supported yet") ||
                (strstr(detail, "does not handle") && strstr(detail, " yet"));
            /* (a source line number in a message is not part of it) */
            if (refused)
                vcc = "refused";
        }
    }
    const char *verdict = "agree";
    LineSet ours;
    if (err)
        error_lines_of(err, path, &ours);
    const bool same_lines =
        expected.count == ours.count &&
        !memcmp(expected.lines.data(), ours.lines.data(),
                sizeof(int) * static_cast<size_t>(ours.count));
    if (refused)
        verdict = "refused";
    else if (clang_rejects && !status)
        verdict = "we-accept";
    else if (!clang_rejects && status)
        verdict = "we-reject";
    else if (clang_rejects && status && !same_lines)
        verdict = "other-lines";
    char *text = text_format(
        "%s: %s\nvcc: %s\nverdict: %s\n", choose_text(gcc, "gcc", "clang"),
        choose_text(clang_rejects, "reject", "accept"), vcc, verdict);
    if (refused)
        text = text_format("%srefused: %s\n", text, detail);
    else if (status && detail)
        text = text_format("%serror: %s\n", text, detail);
    if (!strcmp(verdict, "other-lines"))
        text = text_format("%sreference lines: %s\nour lines: %s\n", text,
                           expected.text(), ours.text());
    return text;
}

void collect_asm_clang(const Host &h, const Options &o, Collected *out)
{
    char *work = work_directory(h);
    char *root = text_format("%s/testsuites/llvm/clang/test", work);
    char *expectations = text_format("%s/src/test/asm-clang", h.source_root);
    bool any = false;
    Collector collector;
    for (const char *dir : std::array<const char *, 8>{
             "CodeGen", "CodeGen/X86", "CodeGen/AArch64", "CodeGenCXX", "Sema",
             "SemaCXX", "C", "Parser"}) {
        char *directory = text_format("%s/%s", root, dir);
        for (const char *suffix : {".c", ".cpp"}) {
            char **names = nullptr;
            int n = directory_names(directory, suffix, &names);
            for (int i = 0; i < n; i++) {
                char *path = text_format("%s/%s", directory, names[i]);
                size_t length = 0;
                char *source = file_text(path, &length);
                if (!source || !has_gnu_asm(source))
                    continue;
                char *name = text_format("%s/%s", dir, names[i]);
                char *run = run_line(source);
                if (!run || strstr(source, "RUN: sed") ||
                    strstr(source, "%clang_cc1") == nullptr) {
                    collector.drop(
                        text_format("%s: no %%clang_cc1 RUN line, or a RUN "
                                    "that rewrites the source first",
                                    name));
                    continue;
                }
                const char *triple = "x86_64-unknown-linux-gnu";
                char *given = nullptr;
                if (run) {
                    if (const char *t = strstr(run, "-triple")) {
                        t += 7;
                        while (*t == ' ' || *t == '=')
                            t++;
                        size_t k = 0;
                        while (t[k] && t[k] != ' ' && t[k] != '\t')
                            k++;
                        given = text_format("%.*s", static_cast<int>(k), t);
                        triple = given;
                    }
                    if (const char *t = strstr(run, "--target=")) {
                        size_t k = 9;
                        while (t[k] && t[k] != ' ' && t[k] != '\t')
                            k++;
                        given =
                            text_format("%.*s", static_cast<int>(k - 9), t + 9);
                        triple = given;
                    }
                    if (contains_word(run, "-fasm-blocks") ||
                        contains_word(run, "-fms-") ||
                        contains_word(run, "-fdeclspec") ||
                        contains_word(run, "-fgnu-inline-asm") ||
                        contains_word(run, "-fno-gnu-inline-asm") ||
                        contains_word(run, "-fobjc") ||
                        contains_word(run, "-fopenmp") ||
                        contains_word(run, "-x cuda") ||
                        contains_word(run, "-x hip") ||
                        contains_word(run, "-x cl") ||
                        contains_word(run, "-cl-std")) {
                        collector.drop(
                            text_format("%s: a Microsoft, Objective-C, GPU or "
                                        "option this suite does not build",
                                        name));
                        continue;
                    }
                }
                bool other_arch = false;
                for (const char *r = strstr(source, "RUN:"); r && !other_arch;
                     r = strstr(r + 4, "RUN:")) {
                    size_t k = strcspn(r, "\n");
                    char *line = text_format("%.*s", static_cast<int>(k), r);
                    for (const char *arch : std::array<const char *, 14>{
                             "mips", "m68k", "msp430", "riscv", "ppc",
                             "powerpc", "s390", "systemz", "sparc", "hexagon",
                             "avr", "bpf", "nvptx", "wasm"})
                        if (strstr(line, arch))
                            other_arch = true;
                }
                if (other_arch) {
                    collector.drop(text_format(
                        "%s: a target other than x86-64 or arm64 Linux", name));
                    continue;
                }
                const bool x86 = !strncmp(triple, "x86_64", 6);
                const bool arm = !strncmp(triple, "aarch64", 7) ||
                                 !strncmp(triple, "arm64", 5);
                if ((!x86 && !arm) || strstr(triple, "windows") ||
                    strstr(triple, "darwin") || strstr(triple, "apple") ||
                    strstr(triple, "msvc") || strstr(triple, "android") ||
                    strstr(triple, "gnux32")) {
                    collector.drop(text_format(
                        "%s: a target other than x86-64 or arm64 Linux", name));
                    continue;
                }
                const bool cxx = !strcmp(suffix, ".cpp");
                char *stem = text_format("%s-%s", dir, names[i]);
                for (char *q = stem; *q; q++)
                    if (*q == '/')
                        *q = '_';
                Test &test =
                    collector.test(name).source(path).directory(directory);
                test.probe({.argv = {},
                            .format = ProbeFormat::Rendered,
                            .expectation =
                                text_format("%s/%s.expect", expectations, stem),
                            .render_argument = path,
                            .verify_reads_streams = true,
                            .render = asm_clang_render});
                test.probe_argument("v++");
                if (arm)
                    test.probe_argument("--target=aarch64-linux-gnu");
                else
                    test.probe_argument("--target=x86_64-linux-gnu");
                test.probe_argument("-nostdinc");
                /* the compiler's own headers, which cc1 finds as well */
                for (const char *headers :
                     {text_format("%s/freestanding", h.headers),
                      text_dup(h.headers)}) {
                    test.probe_argument("-isystem");
                    test.probe_argument(headers);
                }
                test.probe_argument("-x");
                test.probe_argument(choose_text(cxx, "c++", "c"));
                /* (the expectations are of every error of a C++ file) */
                if (cxx)
                    test.probe_argument("-ferror-limit=0");
                if (run) {
                    if (const char *s = strstr(run, "-std=")) {
                        size_t k = 0;
                        while (s[k] && s[k] != ' ' && s[k] != '\t')
                            k++;
                        test.probe_argument(
                            text_format("%.*s", static_cast<int>(k), s));
                    }
                }
                if (run) {
                    /* what selects the code under test: -D, -fblocks, the exception options */
                    for (char *copy = text_dup(run),
                              *word = strtok(copy, " \t");
                         word; word = strtok(nullptr, " \t")) {
                        if (!strncmp(word, "-D", 2) ||
                            !strcmp(word, "-fblocks") ||
                            !strcmp(word, "-fexceptions"))
                            test.probe_argument(text_dup(word));
                        /* (cc1's spelling of the driver's -fexceptions for C++) */
                        if (!strcmp(word, "-fcxx-exceptions"))
                            test.probe_argument("-fexceptions");
                    }
                }
                for (const char *a : {"-fno-color-diagnostics", "-w", "-S",
                                      "-o", port::NULL_DEVICE})
                    test.probe_argument(a);
                test.probe_argument(names[i]);
                any = true;
            }
        }
    }
    /* GCC's tests with an asm statement (work/testsuites/gcc, fetch-testsuites.sh gcc): the files that only
       compile, with the dg-options that select code kept (a dg-error means GCC rejects the file) */
    char *gcc_root = text_format("%s/testsuites/gcc/gcc/testsuite", work);
    for (const char *dir : std::array<const char *, 3>{"gcc.dg", "c-c++-common",
                                                       "gcc.target/aarch64"}) {
        char *directory = text_format("%s/%s", gcc_root, dir);
        for (const char *suffix : {".c", ".cpp"}) {
            char **names = nullptr;
            int n = directory_names(directory, suffix, &names);
            for (int i = 0; i < n; i++) {
                char *path = text_format("%s/%s", directory, names[i]);
                size_t length = 0;
                char *source = file_text(path, &length);
                if (!source || !has_gnu_asm(source))
                    continue;
                char *name = text_format("gcc/%s/%s", dir, names[i]);
                const bool arm = !strncmp(dir, "gcc.target/aarch64", 18);
                if (strstr(source, "dg-do run") ||
                    strstr(source, "dg-require-effective-target") ||
                    strstr(source, "dg-skip-if") ||
                    strstr(source, "dg-do assemble") ||
                    strstr(source, "dg-do link") ||
                    strstr(source, "dg-lto-options") ||
                    (!arm && strstr(source, "{ target ") &&
                     !strstr(source, "x86_64") && !strstr(source, "i?86"))) {
                    collector.drop(
                        text_format("%s: runs, needs a target feature, or is "
                                    "for another target",
                                    name));
                    continue;
                }
                char *stem = text_format("gcc-%s-%s", dir, names[i]);
                for (char *q = stem; *q; q++)
                    if (*q == '/')
                        *q = '_';
                Test &test =
                    collector.test(name).source(path).directory(directory);
                test.probe({.argv = {},
                            .format = ProbeFormat::Rendered,
                            .expectation =
                                text_format("%s/%s.expect", expectations, stem),
                            .render_argument = path,
                            .verify_reads_streams = true,
                            .render = asm_clang_render});
                test.probe_argument("v++");
                test.probe_argument(choose_text(arm,
                                                "--target=aarch64-linux-gnu",
                                                "--target=x86_64-linux-gnu"));
                test.probe_argument("-nostdinc");
                if (arm) {
                    /* vcc's own <arm_neon.h>, <arm_sve.h> and <stdint.h> */
                    for (const char *headers :
                         {text_format("%s/freestanding", h.headers),
                          text_dup(h.headers)}) {
                        test.probe_argument("-isystem");
                        test.probe_argument(headers);
                    }
                }
                test.probe_argument("-x");
                test.probe_argument(
                    choose_text(!strcmp(suffix, ".cpp"), "c++", "c"));
                if (!strcmp(suffix, ".cpp"))
                    test.probe_argument("-ferror-limit=0");
                common::vector<char *> given_flags;
                dg_flags_add(source, &given_flags);
                for (int k = 0; k < std::ssize(given_flags); k++) {
                    const char *f = given_flags[k];
                    if (!strncmp(f, "-D", 2) || !strncmp(f, "-std=", 5) ||
                        !strcmp(f, "-fexceptions") || !strcmp(f, "-fno-pic"))
                        test.probe_argument(f);
                }
                for (const char *a : {"-fno-color-diagnostics", "-w", "-S",
                                      "-o", port::NULL_DEVICE})
                    test.probe_argument(a);
                test.probe_argument(names[i]);
                any = true;
            }
        }
    }
    if (!any)
        collector.drop("asm-clang: no work/testsuites/llvm: "
                       "src/scripts/fetch-testsuites.sh llvm");
    collector_cases("asm-clang", collector, h, o, out);
}

Suite asm_clang_suite = {.name = "asm-clang",
                         .covers = "src/as src/test/asm-clang",
                         .about = "v++ on the inline asm tests of clang's "
                                  "own suite, a verdict per file "
                                  "(src/test/asm-clang)",
                         .collect = collect_asm_clang,
                         .snapshot = true};
SuiteRegistration asm_clang_registration(&asm_clang_suite);

} // namespace

} // namespace vtest_suite
