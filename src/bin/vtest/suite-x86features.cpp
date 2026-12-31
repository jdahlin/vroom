/*
 * The CPU and feature macros of x86-64 (x86features) and arm64 (a64features, the same with its own fixture,
 * src/test/a64features): `v++ -march=CPU -mFEATURE... -mno-FEATURE... -dM -E` on an empty file against what clang
 * printed (src/test/x86features/expected.txt: each case's difference from -march=x86-64, whose macros are baseline.txt;
 * taken once from clang, build-identity macros left out).  Covers every CPU name, ordered enable/disable pairs on four
 * CPUs and every command-line feature on and off in both orders.  The cases run on the pool's threads in one process: the
 * regression test of the shared canonical macros keeping their -dM parameter tokens (they pointed into a job's buffer).
 */
#include "check.h"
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

struct Case {
    char *flags = nullptr;        /* "-march=haswell -msse -mno-avx" */
    common::vector<char *> delta; /* "+K V" or "-K" */
};

/* the fixture: the baseline and the table of flag sets with their deltas, read from src/test/x86features */
struct Context {
    char *root = nullptr;
    const char *name = nullptr;      /* the suite's, and its directory's */
    const char *target = nullptr;    /* --target= */
    common::vector<char *> baseline; /* "K V" */
    common::vector<Case> table;
};

Host suite_host;
FixtureRef<Context> workspace;

bool key_is(const char *line, const char *key, size_t n)
{
    return !strncmp(line, key, n) && (line[n] == ' ' || line[n] == 0);
}

bool identity_macro(const char *line)
{
    return key_is(line, "__VERSION__", 11) ||
           key_is(line, "__clang_version__", 17) ||
           key_is(line, "__clang_patchlevel__", 20);
}

bool less_text(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

void split_lines(char *text, common::vector<char *> *out)
{
    while (char *line = strsep(&text, "\n"))
        if (*line)
            out->push_back(line);
}

void load(Context *c)
{
    size_t n = 0;
    char *text = file_text(
        text_format("%s/src/test/%s/baseline.txt", c->root, c->name), &n);
    split_lines(text, &c->baseline);
    text = file_text(
        text_format("%s/src/test/%s/expected.txt", c->root, c->name), &n);
    common::vector<char *> lines;
    split_lines(text, &lines);
    for (int i = 0; i < std::ssize(lines); i++) {
        if (lines[i][0] == '#')
            continue;
        if (lines[i][0] == '@') {
            Case &k = c->table.emplace_back();
            k.flags = lines[i] + 2;
            continue;
        }
        if (!c->table.empty())
            c->table.back().delta.push_back(lines[i]);
    }
}

char *judge(void *, const Instance &instance)
{
    Context *c = &instance.get(workspace);
    Case &k = c->table[instance.index];
    /* the expected set */
    common::vector<char *> expected;
    for (int i = 0; i < std::ssize(c->baseline); i++)
        expected.push_back(c->baseline[i]);
    for (int d = 0; d < std::ssize(k.delta); d++) {
        const char *line = k.delta[d];
        const char *space = strchr(line + 1, ' ');
        size_t n = strlen(line + 1);
        if (space)
            n = static_cast<size_t>(space - (line + 1));
        for (int i = 0; i < std::ssize(expected); i++)
            if (key_is(expected[i], line + 1, n)) {
                expected[i] = expected.back();
                expected.pop_back();
                break;
            }
        if (line[0] == '+')
            expected.push_back(text_dup(line + 1));
    }
    /* v++'s */
    common::vector<char *> a;
    a.push_back(text_format("--target=%s", c->target));
    char *flags = text_dup(k.flags);
    while (char *f = strsep(&flags, " "))
        a.push_back(text_dup(f));
    a.push_back(text_dup("-dM"));
    a.push_back(text_dup("-E"));
    a.push_back(text_dup("-x"));
    a.push_back(text_dup("c"));
    a.push_back(text_dup(port::NULL_DEVICE));
    char *err = nullptr, *out = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        &out))
        return text_format("%s: %.300s", k.flags, text_or_empty(err));
    common::vector<char *> actual;
    common::vector<char *> lines;
    split_lines(out, &lines);
    for (int i = 0; i < std::ssize(lines); i++)
        if (!strncmp(lines[i], "#define ", 8) && !identity_macro(lines[i] + 8))
            actual.push_back(lines[i] + 8);
    std::sort(expected.begin(), expected.end(), less_text);
    std::sort(actual.begin(), actual.end(), less_text);
    common::vector<char *> problems;
    int x = 0, y = 0;
    while (x < std::ssize(expected) || y < std::ssize(actual)) {
        int order = 0;
        if (x == std::ssize(expected))
            order = 1;
        else if (y == std::ssize(actual))
            order = -1;
        else
            order = strcmp(expected[x], actual[y]);
        if (order == 0) {
            x++;
            y++;
        } else if (order < 0)
            problems.push_back(text_format("missing: %s", expected[x++]));
        else
            problems.push_back(text_format("extra: %s", actual[y++]));
    }
    if (problems.empty())
        return nullptr;
    char *why = text_format("%s: %d differences", k.flags,
                            static_cast<int>(problems.size()));
    for (int i = 0; i < std::ssize(problems) && i < 6; i++)
        why = text_format("%s\n  %s", why, problems[i]);
    return why;
}

/* (set before the suite's cases run) */
const char *suite_name = nullptr;
const char *suite_target = nullptr;

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.root = text_dup(suite_host.source_root);
    c.name = suite_name;
    c.target = suite_target;
    load(&c);
    return nullptr;
}

int suite_run(const char *name, const char *target, const Host &h,
              const Options &o)
{
    suite_name = name;
    suite_target = target;
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    Context
        names; /* (the names of the cases are the table's rows: read here, and again by the fixture) */
    names.root = text_dup(h.source_root);
    names.name = name;
    load(&names);
    for (int i = 0; i < std::ssize(names.table); i++)
        collector.test(names.table[i].flags).uses({workspace});
    return collector_run(name, collector, judge, nullptr, o, false);
}

int x86_run(const Host &h, const Options &o)
{
    return suite_run("x86features", "x86_64-unknown-linux-gnu", h, o);
}

int a64_run(const Host &h, const Options &o)
{
    return suite_run("a64features", "aarch64-unknown-linux-gnu", h, o);
}

Suite features_suite = {
    .name = "x86features",
    .covers = "src/arch/x64 src/test/x86features",
    .about = "x86 -march and -m options: the predefined macros against clang's",
    .run = x86_run};
SuiteRegistration features_registration(&features_suite);

Suite a64_features_suite = {
    .name = "a64features",
    .covers = "src/include/arch/a64/features.h src/test/a64features",
    .about = "arm64's -march and -mcpu: the predefined macros against clang's",
    .run = a64_run};
SuiteRegistration a64_features_registration(&a64_features_suite);

} // namespace

} // namespace vtest_suite
