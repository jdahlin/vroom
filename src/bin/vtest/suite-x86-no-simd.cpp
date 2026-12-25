/*
 * The x86-no-simd suite: no vector or x87 register in code built with -mgeneral-regs-only (the x86 kernel's
 * flags, where SSE, AVX and the x87 stack are off and one such instruction traps).  Every C file of src/test/vcc
 * is compiled with v++ -S at the suite's -O level; it passes when the compile is refused (a float or vector
 * use must be an error, not a crash: the judge runs forked) or when the assembly names no xmm, ymm, zmm,
 * mm or x87 register and has no SSE or x87 mnemonic.  A test that turns SIMD on itself, a function's
 * target("avx2") attribute or -msse/-mavx in its vcc-flags, may use it, as it may under clang, and is not
 * scanned.  ldmxcsr and stmxcsr are allowed: _mm_getcsr and _mm_setcsr make them in clang's output too.
 */
#include "check.h"
#include "collector.h"
#include "collect.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct NoSimdContext {
    char *root = nullptr;
    char *directory = nullptr;
    common::vector<char *> flags; /* the C suites' shared flags and the level */
};

Host suite_host;
Options suite_options;
FixtureRef<NoSimdContext> workspace;

const char *workspace_up(FixtureFrame &, NoSimdContext &c)
{
    c.root = text_dup(suite_host.source_root);
    c.directory = text_format("%s/src/test/vcc", suite_host.source_root);
    c_native_flags(suite_host, suite_options, &c.flags, false, true, false);
    c.flags.push_back(text_dup(
        "--target=x86_64-linux-gnu")); /* (the target, whatever the host is) */
    return nullptr;
}

/* a function's target("...") attribute that names a vector or x87 feature, or such a flag */
bool opts_in(const char *source)
{
    static constexpr std::array<const char *, 5> features = {
        "sse", "avx", "mmx", "f16c", "fma"};
    for (const char *at = source; (at = strstr(at, "target"));) {
        const char *p = at + strlen("target");
        while (*p == ' ')
            p++;
        if (*p == '(') {
            const char *end = strchr(p, ')');
            size_t length = strlen(p);
            if (end)
                length = static_cast<size_t>(end - p);
            char *inside = text_format("%.*s", static_cast<int>(length), p);
            for (const char *feature : features)
                if (strstr(inside, feature)) {
                    free(inside);
                    return true;
                }
            free(inside);
        }
        at = p;
    }
    if (const char *flags = strstr(source, "vcc-flags:")) {
        const char *end = strstr(flags, "*/");
        size_t length = strlen(flags);
        if (end)
            length = static_cast<size_t>(end - flags);
        char *own = text_format("%.*s", static_cast<int>(length), flags);
        for (const char *feature : features) {
            char *flag = text_format("-m%s", feature);
            bool found = strstr(own, flag) != nullptr;
            free(flag);
            if (found) {
                free(own);
                return true;
            }
        }
        free(own);
    }
    return false;
}

char *judge_file(void *, const Instance &instance)
{
    const NoSimdContext *s = &instance.get(workspace);
    char *path = text_format("%s/%s", s->directory, instance.test);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    if (opts_in(text))
        return nullptr;
    common::vector<char *> args;
    for (int k = 0; k < std::ssize(s->flags); k++)
        args.push_back(s->flags[k]);
    /* (the test's own flags: its vcc-flags comment) */
    if (const char *at = strstr(text, "vcc-flags: ")) {
        const char *end = strstr(at, "*/");
        if (end) {
            char *list =
                text_format("%.*s", static_cast<int>(end - at - 11), at + 11);
            char *rest = list;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
                if (*w)
                    args.push_back(text_dup(w));
        }
    }
    for (const char *a :
         std::array<const char *, 4>{"-mgeneral-regs-only", "-S", "-o", "-"})
        args.push_back(text_dup(a));
    args.push_back(path);
    char *diagnostics = nullptr, *assembly = nullptr;
    int status =
        compile_capture(s->root, args.data(), static_cast<int>(args.size()),
                        &diagnostics, &assembly);
    if (status)
        return nullptr; /* refused: clean */
    const char *why = nullptr;
    Regex *registers =
        regex_compile(R"(%(?:[xyz]mm[0-9]+|st\b|st\([0-7]\)|mm[0-7]))", &why);
    Regex *mnemonics = regex_compile(
        R"(^\t(?:f[a-z]+|v?(?:mov(?:ss|sd|aps|apd|ups|upd|dq[au]|q2dq)|cvt[a-z0-9]*|u?comis[sd]|)"
        R"((?:add|sub|mul|div|xor|and|or|sqrt|min|max)[ps][sd]|)"
        R"(p(?:xor|and|or|add|sub|cmp|unpck|shuf|mov[dq]|ins|ext)[a-z0-9]*))\b)",
        &why);
    if (!registers || !mnemonics)
        return text_format("pattern: %s", why);
    for (const char *line = assembly; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *next = nullptr;
        size_t n = 0;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        } else {
            n = strlen(
                line); /* (the last line only: not one scan of the rest per line) */
        }
        if (n && line[0] == '\t' && line[1] != '.') {
            bool bad = regex_search(registers, line, n) ||
                       regex_search(mnemonics, line, n);
            if (bad)
                return text_format("%.*s", static_cast<int>(n - 1), line + 1);
        }
        line = next;
    }
    return nullptr;
}

int run_no_simd(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<NoSimdContext, workspace_up>(
        "workspace", FixtureSuite);
    char *directory = text_format("%s/src/test/vcc", h.source_root);
    const std::array<const char *, 1> suffixes = {".c"};
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    for (char *file : files)
        collector.test(file).uses({workspace});
    return collector_run("x86-no-simd", collector, judge_file, nullptr, o,
                         false);
}

Suite no_simd_suite = {.name = "x86-no-simd",
                       .covers = "src/arch/x64 src/test/vcc",
                       .about = "-mgeneral-regs-only: no vector or x87 "
                                "register in the assembly (src/test/vcc)",
                       .run = run_no_simd};
SuiteRegistration no_simd_registration(&no_simd_suite);

} // namespace

} // namespace vtest_suite
