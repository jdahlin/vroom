/*
 * The msvc-run suite: the judging of the MSVC target's cxx/run job (msvc-run.cpp; was
 * src/scripts/msvc-run-tests.py --judge and --emit).  A judge case is a known-rows file and the Windows
 * job's result lines, with the exit status and the lines of the report the verdict must have; the
 * selection cases read src/test/cxx/run and the real src/scripts/msvc-run-known.txt.  Nothing here needs
 * Windows: the job that produces the result lines does.
 */
#include "check.h"
#include "port/tree.h"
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
    const char *known;
    const char *results;
    int status;
    const char *report; /* a line the report holds ("" : none required) */
    const char *absent; /* a text the report must not hold ("" : none) */
};

constexpr const char *known_rows = "# comment\n"
                                   "layout\toracle\texit 3 want 4\treason\n"
                                   "gap-a\tgap\texit 1 want 0\treason\n"
                                   "ci-a\tcioracle\texit 5 want 6\treason\n"
                                   "nocompile\tcioracle\t\treason\n";

constexpr std::array<JudgeCase, 12> judge_cases = {{
    {.name = "all-pass",
     .known = known_rows,
     .results = "PASS a\nPASS b\nSKIP c\n",
     .status = 0,
     .report = "msvc-run-tests: 2 pass, 0 unexpected, 0 oracle differences, 0 "
               "known gaps "
               "(of 2; 0 from the cache; 1 the oracle does not build)",
     .absent = ""},
    {.name = "known-gap",
     .known = known_rows,
     .results = "PASS a\nFAIL gap-a exit 1 want 0\n",
     .status = 0,
     .report = "msvc-run-tests: 1 pass, 0 unexpected, 0 oracle differences, 1 "
               "known gaps "
               "(of 2; 0 from the cache; 0 the oracle does not build)",
     .absent = ""},
    {.name = "known-cioracle",
     .known = known_rows,
     .results = "FAIL ci-a exit 5 want 6\n",
     .status = 0,
     .report = "msvc-run-tests: 0 pass, 0 unexpected, 1 oracle differences, 0 "
               "known gaps "
               "(of 1; 0 from the cache; 0 the oracle does not build)",
     .absent = ""},
    {.name = "oracle-kind-does-not-apply",
     .known = known_rows,
     .results = "FAIL layout exit 3 want 4\n",
     .status = 1,
     .report = "FAIL layout exit 3 want 4",
     .absent = "XPASS"},
    {.name = "known-compile-result",
     .known = known_rows,
     .results = "COMPILE nocompile\n",
     .status = 0,
     .report = "1 oracle differences",
     .absent = ""},
    {.name = "known-passes-now",
     .known = known_rows,
     .results = "PASS gap-a\n",
     .status = 1,
     .report =
         "XPASS gap-a passes but is listed in src/scripts/msvc-run-known.txt",
     .absent = ""},
    {.name = "known-with-another-result",
     .known = known_rows,
     .results = "FAIL gap-a exit 2 want 0\n",
     .status = 1,
     .report = "FAIL gap-a exit 2 want 0  (listed with: exit 1 want 0)",
     .absent = ""},
    {.name = "unknown-failure",
     .known = known_rows,
     .results = "PASS a\nFAIL b exit 7 want 0\n",
     .status = 1,
     .report = "FAIL b exit 7 want 0",
     .absent = ""},
    {.name = "unknown-link",
     .known = known_rows,
     .results = "LINK b\n",
     .status = 1,
     .report = "LINK b",
     .absent = ""},
    {.name = "unknown-crash",
     .known = known_rows,
     .results = "CRASH b\nEMPTY c\n",
     .status = 1,
     .report = "EMPTY c",
     .absent = ""},
    {.name = "known-compile-listed-as-fail",
     .known = known_rows,
     .results = "FAIL nocompile exit 1\n",
     .status = 1,
     .report = "FAIL nocompile exit 1  (listed with: )",
     .absent = ""},
    {.name = "other-lines-ignored",
     .known = known_rows,
     .results = "TIME oracle 3.5\nnoise\nPASS a\n",
     .status = 0,
     .report = "1 pass, 0 unexpected",
     .absent = ""},
}};

struct MsvcContext {
    CheckCases cases;
    char *directory = nullptr;
    const char *root = nullptr;
};

MsvcContext context;

char *judge_msvc(void *, int index)
{
    const char *name = context.cases.names.v[index];
    for (const JudgeCase &c : judge_cases) {
        if (strcmp(c.name, name))
            continue;
        char *known = text_format("%s/%s.known", context.directory, c.name);
        FILE *f = fopen(known, "w");
        if (!f)
            return text_format("%s: cannot write %s", name, known);
        fputs(c.known, f);
        fclose(f);
        char *report = nullptr;
        int status = msvc_run_judge(known, c.results, &report);
        if (status != c.status)
            return text_format("%s: status %d, want %d\n%s", name, status,
                               c.status, report);
        if (*c.report && !strstr(report, c.report))
            return text_format("%s: the report lacks \"%s\":\n%s", name,
                               c.report, report);
        if (*c.absent && strstr(report, c.absent))
            return text_format("%s: the report has \"%s\":\n%s", name, c.absent,
                               report);
        return nullptr;
    }
    if (!strcmp(name, "known-file-rows")) {
        char *path =
            text_format("%s/src/scripts/msvc-run-known.txt", context.root);
        size_t length = 0;
        char *text = file_text(path, &length);
        if (!text)
            return text_format("cannot read %s", path);
        int rows = 0;
        for (char *rest = text, *line = nullptr;
             (line = strsep(&rest, "\n"));) {
            if (!*line || *line == '#')
                continue;
            int tabs = 0;
            for (const char *p = line; *p; p++)
                tabs += *p == '\t';
            if (tabs != 3)
                return text_format("%s: row \"%s\" has %d fields", path, line,
                                   tabs + 1);
            const char *kind = strchr(line, '\t') + 1;
            if (strncmp(kind, "gap\t", 4) && strncmp(kind, "oracle\t", 7) &&
                strncmp(kind, "cioracle\t", 9))
                return text_format("%s: unknown kind in \"%s\"", path, line);
            rows++;
        }
        if (!rows)
            return text_format("%s has no rows", path);
        return nullptr;
    }
    if (!strcmp(name, "ci-result-lines")) {
        /* the lines of CI run 49227848883's judge job (shufflevector-pack no longer refuses: main's rows), against the real known rows */
        char *path =
            text_format("%s/src/scripts/msvc-run-known.txt", context.root);
        char *report = nullptr;
        int status = msvc_run_judge(
            path,
            "PASS a\nCOMPILE  member-pointers-initialization\n"
            "FAIL  old-class-templates exit 0 want -2147483645\n",
            &report);
        if (status)
            return text_format("%s: status %d\n%s", name, status, report);
        return nullptr;
    }
    if (!strcmp(name, "select-150") || !strcmp(name, "select-5")) {
        int count = 150;
        if (!strcmp(name, "select-5"))
            count = 5;
        int selected = 0;
        char *lines = msvc_run_select(context.root, count, &selected);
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
    context.directory = text_format("%s/msvc-run", o.out_directory);
    if (!port::tree_remove(context.directory) ||
        !port::tree_make(context.directory))
        return 1;
    context.cases.suite = "msvc-run";
    for (const JudgeCase &c : judge_cases)
        context.cases.names.add() = text_dup(c.name);
    context.cases.names.add() = text_dup("known-file-rows");
    context.cases.names.add() = text_dup("ci-result-lines");
    context.cases.names.add() = text_dup("select-150");
    context.cases.names.add() = text_dup("select-5");
    context.cases.judge = judge_msvc;
    return check_run(&context.cases, o);
}

Suite msvc_run_suite = {.name = "msvc-run",
                        .about = "the MSVC target's cxx/run job: the programs "
                                 "selected, the result lines judged",
                        .run = run_msvc};
SuiteRegistration msvc_run_registration(&msvc_run_suite);

} // namespace

} // namespace vtest_suite
