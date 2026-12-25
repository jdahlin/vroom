// The cxx-apple suite: arm64-apple-macos C++ built straight to VIR (-fvir-cxx=only).  Nothing runs the
// code: each src/test/cxx/apple/*.cpp is compiled to assembly at -O0 and -O2 with VIR's verifier and
// allocation check, and its `// CHECK: SYMBOL: RE` (`CHECK-O2:` at -O2 only) lines must match the text of that function (RE a
// regular expression, \n between instructions); `// PREBUILT: SYMBOL` must be reported prebuilt at -O0.
#include "check.h"
#include "collector.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the directory of the programs */
struct AppleContext {
    char *directory = nullptr;
};

Host suite_host;
FixtureRef<AppleContext> workspace;

const char *workspace_up(FixtureFrame &, AppleContext &c)
{
    c.directory = text_format("%s/src/test/cxx/apple", suite_host.source_root);
    return nullptr;
}

/* the text of function SYMBOL in the assembly: after its label, up to the Lfe label; null when missing */
char *function_text(const char *assembly, const char *symbol)
{
    char *label = text_format("\n%s:\n", symbol);
    const char *at = strstr(assembly, label);
    free(label);
    if (!at)
        return nullptr;
    const char *start = at + strlen(symbol) + 3;
    for (const char *line = start; *line;) {
        if (!strncmp(line, "Lfe", 3) && line[3] >= '0' && line[3] <= '9') {
            const char *p = line + 3;
            while (*p >= '0' && *p <= '9')
                p++;
            if (*p == ':')
                return text_format("%.*s", static_cast<int>(line - start),
                                   start);
        }
        const char *eol = strchr(line, '\n');
        if (!eol)
            break;
        line = eol + 1;
    }
    return nullptr;
}

/* a line of the diagnostics that is not vir's report */
char *other_lines(const char *err)
{
    char *other = text_dup("");
    for (const char *line = err; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        if (n && strncmp(line, "vir: ", 5))
            other = text_format("%s%.*s\n", other, static_cast<int>(n), line);
        line = next;
    }
    return other;
}

char *judge_apple(void *, const Instance &instance)
{
    const AppleContext &apple = instance.get(workspace);
    const char *name = instance.test;
    char *path = text_format("%s/%s", apple.directory, name);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    for (const char *level : std::array<const char *, 2>{"-O0", "-O2"}) {
        common::vector<char *> args;
        for (const char *f : std::array<const char *, 12>{
                 "--target=arm64-apple-macos", "-x", "c++", "-std=c++20", level,
                 "-w", "-nostdinc", "-fvir-cxx=only", "-fvir-verify",
                 "-fvir-check", "-fvir-report", "-S"})
            args.push_back(text_dup(f));
        args.push_back(text_dup("-o"));
        args.push_back(text_dup("-"));
        args.push_back(path);
        char *err = nullptr, *assembly = nullptr;
        /* -fvir-report writes its `vir: ` lines to the process's standard error, not the job's */
        Capture streams;
        capture_begin(&streams);
        int status =
            compile_capture(apple.directory, args.data(),
                            static_cast<int>(args.size()), &err, &assembly);
        char *report = nullptr;
        char *unused_out = nullptr;
        size_t report_length = 0, unused_length = 0;
        capture_end(&streams, &unused_out, &unused_length, &report,
                    &report_length);
        char *other = other_lines(err);
        other = text_format("%s%s", other, other_lines(report));
        for (const char *line = text; line && *line;) {
            const char *eol = strchr(line, '\n');
            const char *next = nullptr;
            if (eol)
                next = eol + 1;
            if (!strncmp(line, "// PREBUILT: ", 13) && !strcmp(level, "-O0")) {
                const char *s = line + 13;
                const char *e = s;
                while (*e && *e != ' ' && *e != '\n')
                    e++;
                /* (-O2 inlines some of them away) */
                char *a = text_format("vir: %.*s", static_cast<int>(e - s), s);
                char *b = text_format("vir: _%.*s", static_cast<int>(e - s), s);
                bool found = false;
                for (char *needle : {a, b}) {
                    for (const char *at = report; (at = strstr(at, needle));
                         at++) {
                        const char *colon = strstr(at, ": prebuilt");
                        const char *nl = strchr(at, '\n');
                        if (colon && (!nl || colon < nl))
                            found = true;
                    }
                }
                if (!found)
                    return text_format("%s %s: %.*s: not prebuilt", name, level,
                                       static_cast<int>(e - s), s);
            }
            line = next;
        }
        if (status || *other)
            return text_format("%s %s: %s", name, level, other);
        for (const char *line = text; line && *line;) {
            const char *eol = strchr(line, '\n');
            const char *next = nullptr;
            size_t n = strlen(line);
            if (eol) {
                next = eol + 1;
                n = static_cast<size_t>(eol - line);
            }
            size_t marker = 0;
            if (!strncmp(line, "// CHECK: ", 10))
                marker = 10;
            if (!strncmp(line, "// CHECK-O2: ", 13) && !strcmp(level, "-O2"))
                marker = 13;
            if (marker) {
                const char *s = line + marker;
                const char *colon = strstr(s, ": ");
                if (colon && colon < line + n) {
                    char *symbol =
                        text_format("%.*s", static_cast<int>(colon - s), s);
                    const char *re = colon + 2;
                    auto rn = static_cast<size_t>(line + n - re);
                    while (rn && (re[rn - 1] == ' ' || re[rn - 1] == '\r'))
                        rn--;
                    char *pattern =
                        text_format("%.*s", static_cast<int>(rn), re);
                    char *body = function_text(assembly, symbol);
                    const char *why = nullptr;
                    Regex *rx = regex_compile(pattern, &why);
                    if (!rx)
                        return text_format("%s: bad pattern %s: %s", name,
                                           pattern, why);
                    if (!body || !regex_search(rx, body, strlen(body)))
                        return text_format("%s %s: %s: %s", name, level, symbol,
                                           pattern);
                }
            }
            line = next;
        }
    }
    return nullptr;
}

int run_apple(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<AppleContext, workspace_up>(
        "workspace", FixtureSuite);
    char *directory = text_format("%s/src/test/cxx/apple", h.source_root);
    const std::array<const char *, 1> suffixes = {".cpp"};
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    if (files.empty()) {
        fprintf(stderr, "cxx-apple: no tests found\n");
        return 1;
    }
    for (char *file : files)
        collector.test(file).uses({workspace});
    return collector_run("cxx-apple", collector, judge_apple, nullptr, o, true);
}

Suite apple_suite = {.name = "cxx-apple",
                     .covers = "src/frontend/cplusplus src/test/cxx/apple",
                     .about = "arm64-apple-macos C++ built straight to VIR, "
                              "assembly checked per function",
                     .run = run_apple};
SuiteRegistration apple_registration(&apple_suite);

} // namespace

} // namespace vtest_suite
