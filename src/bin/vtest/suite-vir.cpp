/*
 * The vir suite: VIR's own tests (doc/SPEC-vir.md 17), the .vir files below src/test/vir.  A unit has directives in comments
 * at its top (`; PASSES: canon`), a line `; ---`, and the expected output of `virtest FILE`: the unit
 * printed, or the errors.  virtest runs in a forked child of this process from the test directory (so the
 * file names in syntax errors are stable); a test passes when the standard output is exactly the expected
 * text, the exit status is 0 (1 for a file under bad/), and for bad/RULE-name.vir every error line carries
 * that rule id.  virtest itself prints the unit, parses it again and prints it a second time: print-parse-print
 * identical (SPEC 11.1).  The case `selftest` is virtest --selftest, the builder API.
 */
#include "vir/diff-form.h"
#include "../virtest/virtest.h"
#include "check.h"
#include "collector.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

using Rule = std::array<char, 3>;

struct VirCases {
    char *directory = nullptr;
    bool bless =
        false; /* --bless: rewrite the expected part of each test (pass -k PATTERN) */
};

/* the text after the line `; ---`; null when there is none */
const char *expected_text(const char *text, size_t length)
{
    const char *stop = text + length;
    for (const char *line = text; line < stop;) {
        const char *end = static_cast<const char *>(
            memchr(line, '\n', static_cast<size_t>(stop - line)));
        if (!end)
            return nullptr;
        if (end - line >= 5 && !memcmp(line, "; ---", 5)) {
            const char *p = line + 5;
            while (p < end && (*p == ' ' || *p == '\r'))
                p++;
            if (p == end)
                return end + 1;
        }
        line = end + 1;
    }
    return nullptr;
}

/* after position i: `: X9: `, the rule id of an error line */
bool rule_tail(const char *line, size_t length, size_t i, Rule &rule)
{
    if (i + 6 > length || line[i] != ':' || line[i + 1] != ' ')
        return false;
    char a = line[i + 2], b = line[i + 3];
    if (a < 'A' || a > 'Z' || b < '0' || b > '9' || line[i + 4] != ':' ||
        line[i + 5] != ' ')
        return false;
    rule[0] = a;
    rule[1] = b;
    rule[2] = 0;
    return true;
}

/* the rule id of one error line `@f: S1: ...` or `@f b3.1: S1: ...`; false when the line is none */
bool rule_of_line(const char *line, size_t length, Rule &rule)
{
    if (length < 3 || line[0] != '@')
        return false;
    size_t token = 1;
    while (token < length && line[token] != ' ')
        token++;
    if (token >= 2 && line[token - 1] == ':' &&
        rule_tail(line, length, token - 1, rule))
        return true;
    if (token + 1 < length && line[token + 1] == 'b') {
        size_t j = token + 2;
        size_t digits = 0;
        while (j < length && line[j] >= '0' && line[j] <= '9') {
            j++;
            digits++;
        }
        if (!digits)
            return false;
        if (j < length && line[j] == '.') {
            size_t k = j + 1, more = 0;
            while (k < length && line[k] >= '0' && line[k] <= '9') {
                k++;
                more++;
            }
            if (more)
                j = k;
        }
        return rule_tail(line, length, j, rule);
    }
    return false;
}

/* run virtest (the options or file first, then second when given) in this (forked) process, streams captured */
int virtest_captured(const char *first, const char *second, char **out,
                     size_t *out_length, char **err, size_t *err_length)
{
    std::array<char *, 4> arguments = {const_cast<char *>("virtest"),
                                       const_cast<char *>(first), nullptr,
                                       nullptr};
    int count = 2;
    if (second) {
        arguments[2] = const_cast<char *>(second);
        count = 3;
    }
    Capture capture;
    capture_begin(&capture);
    int status = virtest::run(count, arguments.data());
    capture_end(&capture, out, out_length, err, err_length);
    return status;
}

char *judge_selftest()
{
    char *out = nullptr, *err = nullptr;
    size_t out_length = 0, err_length = 0;
    int status = virtest_captured("--selftest", nullptr, &out, &out_length,
                                  &err, &err_length);
    if (status == 0 && !strcmp(out, "selftest: ok\n"))
        return nullptr;
    return text_format("status %d\n%s%s", status, out, err);
}

char *judge_unit(const VirCases *v, const char *rel)
{
    char *path = text_format("%s/%s", v->directory, rel);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    bool diff_form = false;
    text = vir::diff_form_expand(text, &length, &diff_form);
    const char *want = expected_text(text, length);
    if (v->bless && diff_form)
        return text_dup("in diff form: edit the + lines");
    if (v->bless) {
        if (chdir(v->directory))
            return text_dup("cannot enter the test directory");
        char *out = nullptr, *err = nullptr;
        size_t out_length = 0, err_length = 0;
        virtest_captured("--bless", rel, &out, &out_length, &err, &err_length);
        return nullptr;
    }
    if (!want)
        return text_format("no expected output: vtest vir --bless -k %s", rel);
    if (chdir(v->directory))
        return text_dup("cannot enter the test directory");
    char *out = nullptr, *err = nullptr;
    size_t out_length = 0, err_length = 0;
    int status =
        virtest_captured(rel, nullptr, &out, &out_length, &err, &err_length);
    bool bad = !strncmp(rel, "bad/", 4);
    int want_status = 0;
    if (bad)
        want_status = 1;
    if (status != want_status)
        return text_format("exit status %d, expected %d\n%.800s%.800s", status,
                           want_status, out, err);
    Rule rule = {};
    if (bad && rel[4] >= 'A' && rel[4] <= 'Z' && rel[5] >= '0' &&
        rel[5] <= '9' && rel[6] == '-') {
        rule[0] = rel[4];
        rule[1] = rel[5];
        bool found = false;
        for (const char *line = out; *line;) {
            const char *end = strchr(line, '\n');
            size_t n = strlen(line);
            if (end)
                n = static_cast<size_t>(end - line);
            Rule got = {};
            if (rule_of_line(line, n, got)) {
                if (strcmp(got.data(), rule.data()))
                    return text_format(
                        "expected exactly the rule %s, got %s\n%.800s",
                        rule.data(), got.data(), out);
                found = true;
            }
            if (!end)
                break;
            line = end + 1;
        }
        if (!found)
            return text_format("expected exactly the rule %s, got none\n%.800s",
                               rule.data(), out);
    }
    size_t want_length = length - static_cast<size_t>(want - text);
    if (want_length != out_length || memcmp(want, out, out_length)) {
        const char *at = out;
        size_t line_no = 1;
        size_t i = 0;
        while (i < out_length && i < want_length && out[i] == want[i]) {
            if (out[i] == '\n')
                line_no++;
            i++;
        }
        (void)at;
        return text_format("output differs from the expectation at line %zu "
                           "(%zu bytes, expected %zu)",
                           line_no, out_length, want_length);
    }
    return nullptr;
}

Host suite_host;
Options suite_options;
FixtureRef<VirCases> workspace;

const char *workspace_up(FixtureFrame &, VirCases &v)
{
    v.bless = suite_options.bless;
    v.directory = text_format("%s/src/test/vir", suite_host.source_root);
    return nullptr;
}

char *judge_vir(void *, const Instance &instance)
{
    const VirCases *v = &instance.get(workspace);
    const char *rel = instance.test;
    if (!strcmp(rel, "selftest"))
        return judge_selftest();
    return judge_unit(v, rel);
}

int run_vir(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<VirCases, workspace_up>("workspace",
                                                                 FixtureSuite);
    char *directory = text_format("%s/src/test/vir", h.source_root);
    const std::array<const char *, 1> suffixes = {".vir"};
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    for (char *file : files)
        collector.test(file).uses({workspace});
    collector.test("selftest").uses({workspace});
    /* the uses of vir::emit that must not compile need a host C++ compiler's diagnostics: not collected */
    collector.drop(
        "compile-fail/*.cpp: the headers are checked by a host C++ compiler");
    return collector_run("vir", collector, judge_vir, nullptr, o, true);
}

Suite vir_suite = {.name = "vir",
                   .covers = "src/test/vir src/vir",
                   .about = "VIR's units (src/test/vir): parser, printer, "
                            "verifier, canon, dominators, passes",
                   .run = run_vir};
SuiteRegistration vir_registration(&vir_suite);

} // namespace

} // namespace vtest_suite
