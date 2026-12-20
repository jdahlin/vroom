/*
 * The probe-outcomes suite: the cases of tests/outcomes.tsv, each doing what its BEHAVIOUR column says (pass, fail,
 * a fault, an abort, an exit status).  Not run by `vtest`: the s1-acceptance suite runs it as a child.
 */
#include "check.h"
#include "collector.h"
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

Array<char *> behaviours;

char *judge(void *, const Instance &instance)
{
    int index = instance.index;
    const char *what = behaviours[index];
    if (!strcmp(what, "fail"))
        return text_dup("fails on purpose");
    if (!strcmp(what, "segv"))
        raise(SIGSEGV);
    if (!strcmp(what, "abort"))
        abort();
    if (!strcmp(what, "hang"))
        for (;;)
            pause();
    if (!strcmp(what, "exit3"))
        exit(3);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    size_t length = 0;
    char *text = file_text(
        text_format("%s/src/bin/vtest/tests/outcomes.tsv", h.source_root),
        &length);
    if (!text) {
        fprintf(stderr, "probe-outcomes: no tests/outcomes.tsv\n");
        return 2;
    }
    Collector collector;
    for (char *line = strtok(text, "\n"); line; line = strtok(nullptr, "\n")) {
        if (*line == '#')
            continue;
        char *copy = text_dup(line);
        char *id = strsep(&copy, "\t");
        char *what = strsep(&copy, "\t");
        Test &test = collector.test(id);
        strsep(&copy, "\t"); /* expected outcome belongs to s1-acceptance */
        if (copy && *copy) {
            char *end = nullptr;
            errno = 0;
            long ms = strtol(copy, &end, 10);
            if (errno || *end || ms <= 0 || ms > INT_MAX) {
                fprintf(stderr,
                        "probe-outcomes: invalid TIMEOUT_MS for %s: %s\n", id,
                        copy);
                return 2;
            }
            test.timeout(static_cast<int>(ms));
        }
        behaviours.add() = what;
    }
    return collector_run("probe-outcomes", collector, judge, nullptr, o, true);
}

Suite probe_suite = {.name = "probe-outcomes",
                     .about = "child of s1-acceptance: one case per outcome",
                     .run = run_suite,
                     .probe = true};
SuiteRegistration probe_registration(&probe_suite);

} // namespace

} // namespace vtest_suite
