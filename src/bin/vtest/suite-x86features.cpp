/*
 * x86 CPU and feature macros: `v++ -march=CPU -mFEATURE... -mno-FEATURE... -dM -E` on an empty file against what clang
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
    char *flags = nullptr; /* "-march=haswell -msse -mno-avx" */
    Array<char *> delta;   /* "+K V" or "-K" */
};

/* the fixture: the baseline and the table of flag sets with their deltas, read from src/test/x86features */
struct Context {
    char *root = nullptr;
    Array<char *> baseline; /* "K V" */
    Array<Case> table;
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

void split_lines(char *text, Array<char *> *out)
{
    while (char *line = strsep(&text, "\n"))
        if (*line)
            out->add() = line;
}

void load(Context *c)
{
    size_t n = 0;
    char *text = file_text(
        text_format("%s/src/test/x86features/baseline.txt", c->root), &n);
    split_lines(text, &c->baseline);
    text = file_text(
        text_format("%s/src/test/x86features/expected.txt", c->root), &n);
    Array<char *> lines;
    split_lines(text, &lines);
    for (int i = 0; i < lines.n; i++) {
        if (lines[i][0] == '#')
            continue;
        if (lines[i][0] == '@') {
            Case &k = c->table.add();
            k.flags = lines[i] + 2;
            continue;
        }
        if (c->table.n)
            c->table[c->table.n - 1].delta.add() = lines[i];
    }
}

char *judge(void *, const Instance &instance)
{
    Context *c = &instance.get(workspace);
    Case &k = c->table[instance.index];
    /* the expected set */
    Array<char *> expected;
    for (int i = 0; i < c->baseline.n; i++)
        expected.add() = c->baseline[i];
    for (int d = 0; d < k.delta.n; d++) {
        const char *line = k.delta[d];
        const char *space = strchr(line + 1, ' ');
        size_t n = strlen(line + 1);
        if (space)
            n = static_cast<size_t>(space - (line + 1));
        for (int i = 0; i < expected.n; i++)
            if (key_is(expected[i], line + 1, n)) {
                expected[i] = expected[expected.n - 1];
                expected.n--;
                break;
            }
        if (line[0] == '+')
            expected.add() = text_dup(line + 1);
    }
    /* v++'s */
    Array<char *> a;
    a.add() = text_dup("--target=x86_64-unknown-linux-gnu");
    char *flags = text_dup(k.flags);
    while (char *f = strsep(&flags, " "))
        a.add() = text_dup(f);
    a.add() = text_dup("-dM");
    a.add() = text_dup("-E");
    a.add() = text_dup("-x");
    a.add() = text_dup("c");
    a.add() = text_dup(port::NULL_DEVICE);
    char *err = nullptr, *out = nullptr;
    if (compile_capture(c->root, a.v, a.n, &err, &out))
        return text_format("%s: %.300s", k.flags, text_or_empty(err));
    Array<char *> actual;
    Array<char *> lines;
    split_lines(out, &lines);
    for (int i = 0; i < lines.n; i++)
        if (!strncmp(lines[i], "#define ", 8) && !identity_macro(lines[i] + 8))
            actual.add() = lines[i] + 8;
    std::sort(&expected[0], &expected[0] + expected.n, less_text);
    std::sort(&actual[0], &actual[0] + actual.n, less_text);
    Array<char *> problems;
    int x = 0, y = 0;
    while (x < expected.n || y < actual.n) {
        int order = 0;
        if (x == expected.n)
            order = 1;
        else if (y == actual.n)
            order = -1;
        else
            order = strcmp(expected[x], actual[y]);
        if (order == 0) {
            x++;
            y++;
        } else if (order < 0)
            problems.add() = text_format("missing: %s", expected[x++]);
        else
            problems.add() = text_format("extra: %s", actual[y++]);
    }
    if (!problems.n)
        return nullptr;
    char *why = text_format("%s: %d differences", k.flags, problems.n);
    for (int i = 0; i < problems.n && i < 6; i++)
        why = text_format("%s\n  %s", why, problems[i]);
    return why;
}

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.root = text_dup(suite_host.source_root);
    load(&c);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    Context
        names; /* (the names of the cases are the table's rows: read here, and again by the fixture) */
    names.root = text_dup(h.source_root);
    load(&names);
    for (int i = 0; i < names.table.n; i++)
        collector.test(names.table[i].flags).uses({workspace});
    return collector_run("x86features", collector, judge, nullptr, o, false);
}

Suite features_suite = {
    .name = "x86features",
    .covers = "src/arch/x64 src/test/x86features",
    .about = "x86 -march and -m options: the predefined macros against clang's",
    .run = run_suite};
SuiteRegistration features_registration(&features_suite);

} // namespace

} // namespace vtest_suite
