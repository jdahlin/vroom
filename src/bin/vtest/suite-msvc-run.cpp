/*
 * The msvc-run suite: the judging of the MSVC target's cxx/run job (msvc-run.cpp) and its selection
 * of programs.  Nothing here needs Windows: the job that produces the result lines does.
 */
#include "check.h"
#include "collector.h"
#include "msvc-run.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct JudgeCase {
    const char *name;
    const char *results;
    int status;
    const char *report; /* a line the report holds */
};

constexpr std::array<JudgeCase, 7> judge_cases = {{
    {.name = "all-pass",
     .results = "TIME link 3.5\nnoise\nPASS  a\nPASS  b\n",
     .status = 0,
     .report = "msvc-run-tests: 2 pass, 0 failed"},
    {.name = "failure",
     .results = "PASS  a\nFAIL  b exit 7 want 0\n",
     .status = 1,
     .report = "FAIL  b exit 7 want 0\nmsvc-run-tests: 1 pass, 1 failed"},
    {.name = "no-link",
     .results = "PASS  a\nLINK  b\n",
     .status = 1,
     .report = "LINK  b"},
    {.name = "no-compile",
     .results = "PASS  a\nCOMPILE  b\n",
     .status = 1,
     .report = "COMPILE  b"},
    {.name = "reasons",
     .results = "PASS  a\nCOMPILE  b exit 1 b.cpp:2:1: error: no PASS\n"
                "LINK  c exit 1120 c.obj : error LNK2019: unresolved f\n",
     .status = 1,
     .report = "COMPILE  b exit 1 b.cpp:2:1: error: no PASS\n"
               "LINK  c exit 1120 c.obj : error LNK2019: unresolved f\n"
               "msvc-run-tests: 1 pass, 2 failed"},
    {.name = "crash-and-empty",
     .results = "PASS  a\nCRASH  b\nEMPTY  c\n",
     .status = 1,
     .report = "CRASH  b\nEMPTY  c\n"},
    {.name = "no-results",
     .results = "TIME link 3.5\n",
     .status = 1,
     .report = "0 pass, 0 failed"},
}};

struct VerdictCase {
    const char *name = nullptr;
    port::ChildExit how;
    int want = 0;
    const char *line = nullptr;
};

constexpr std::array<VerdictCase, 4> verdict_cases = {{
    {.name = "verdict-low-byte",
     .how = {.code = 256 + 7, .signal = 0},
     .want = 7,
     .line = "PASS  p\n"},
    {.name = "verdict-negative",
     .how = {.code = -1, .signal = 0},
     .want = 255,
     .line = "PASS  p\n"},
    {.name = "verdict-exit",
     .how = {.code = 3, .signal = 0},
     .want = 0,
     .line = "FAIL  p exit 3 want 0\n"},
    /* (an exception is no exit status, whatever its low byte) */
    {.name = "verdict-crash",
     .how = {.code = 0, .signal = 5},
     .want = 0,
     .line = "FAIL  p crashed (5) want 0\n"},
}};

struct MsvcContext {
    const char *root =
        nullptr; /* the checkout: nothing to set up, the judge reads it */
};

MsvcContext context;

char *judge_msvc(void *, const Instance &instance)
{
    const char *name = instance.test;
    for (const JudgeCase &c : judge_cases) {
        if (strcmp(c.name, name))
            continue;
        char *report = nullptr;
        int status = msvc_run_judge(c.results, &report);
        if (status != c.status)
            return text_format("%s: status %d, want %d\n%s", name, status,
                               c.status, report);
        if (!strstr(report, c.report))
            return text_format("%s: the report lacks \"%s\":\n%s", name,
                               c.report, report);
        return nullptr;
    }
    for (const VerdictCase &c : verdict_cases) {
        if (strcmp(c.name, name))
            continue;
        char *line = msvc_run_verdict("p", c.how, c.want);
        if (strcmp(line, c.line))
            return text_format("%s: got %s", name, line);
        return nullptr;
    }
    if (!strcmp(name, "select-150") || !strcmp(name, "select-5")) {
        int count = 150;
        if (!strcmp(name, "select-5"))
            count = 5;
        MsvcSelection s = msvc_run_select(context.root, count, "x86_64");
        char *lines = s.sources;
        int selected = s.count;
        if (selected < 1 || selected > count + count / 2 + 2)
            return text_format("%s: %d programs selected", name, selected);
        int seen = 0;
        for (char *rest = lines, *line = nullptr;
             (line = strsep(&rest, "\n"));) {
            if (!*line)
                continue;
            seen++;
            char *space = strchr(line, ' ');
            if (!space)
                return text_format("%s: line \"%s\"", name, line);
            char *path = text_format("%s/%.*s", context.root,
                                     static_cast<int>(strcspn(space + 1, " ")),
                                     space + 1);
            if (!file_exists(path))
                return text_format("%s: %s does not exist", name, path);
            char *source = file_text(path, nullptr);
            if (source &&
                (strstr(source, "assert") || strstr(source, "__FILE__")))
                return text_format("%s: %s is not selectable", name, path);
        }
        /* (a twin is selected in place of the Itanium program) */
        MsvcSelection all = msvc_run_select(context.root, 1 << 20, "x86_64");
        if (strstr(all.sources, "cxx/run/vir-direct-popcount-bit-int.cpp") ||
            !strstr(all.sources, "run-msvc/vir-direct-popcount-bit-int.cpp"))
            return text_format("%s: a run-msvc twin is not used", name);
        if (strstr(all.sources, "/ext-clang-builtin-thread-pointer.cpp"))
            return text_format("%s: an os!=windows program selected", name);
        if (strstr(all.sources, "/typeid-null-pointer-behind-comma.cpp"))
            return text_format("%s: a program that skips Windows selected",
                               name);
        if (seen != selected)
            return text_format("%s: %d lines for %d programs", name, seen,
                               selected);
        return nullptr;
    }
    return text_format("%s: no such case", name);
}

int run_msvc(const Host &h, const Options &o)
{
    context.root = h.source_root;
    Collector collector;
    for (const JudgeCase &c : judge_cases)
        collector.test(c.name);
    for (const VerdictCase &c : verdict_cases)
        collector.test(c.name);
    collector.test("select-150");
    collector.test("select-5");
    return collector_run("msvc-run", collector, judge_msvc, nullptr, o, false);
}

Suite msvc_run_suite = {.name = "msvc-run",
                        .about = "the MSVC target's cxx/run job: the programs "
                                 "selected, the result lines judged",
                        .run = run_msvc};
SuiteRegistration msvc_run_registration(&msvc_run_suite);

} // namespace

} // namespace vtest_suite
