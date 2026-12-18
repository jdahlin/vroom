/*
 * The noop suite: a fixed catalogue of cases that do nothing (doc/SEP-3-baseline.md, SEP-3 S0).  Every
 * case passes at once, so `vtest noop --collect-only` times collection alone and `vtest noop -j N` the
 * dispatch of precollected cases: no compiler, linker or program runs.  The catalogue is NOOP_CASES names
 * "case-NNNNN", the same on every host; it is not in `vtest`'s cost in any way that matters (a few ms).
 */
#include "check.h"
#include "collector.h"
#include <stdio.h>

namespace vtest_suite
{

namespace
{

constexpr int noop_cases = 20000;

CheckCases cases;

char *judge(void *, int)
{
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    cases.suite = "noop";
    for (int i = 0; i < noop_cases; i++)
        cases.names.add() = text_format("case-%05d", i);
    cases.judge = judge;
    return collector_run_cases(&cases, o);
}

Suite noop_suite = {.name = "noop",
                    .about = "20000 cases that pass at once: the cost of "
                             "collection and dispatch alone",
                    .run = run_suite};
SuiteRegistration noop_registration(&noop_suite);

} // namespace

} // namespace vtest_suite
