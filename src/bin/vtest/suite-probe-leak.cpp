/*
 * The probe-leak suite: one case leaves state behind (a global), the next one fails when it sees it (child of
 * s1-acceptance; `vtest` leaves it out).  In one worker the second case fails; with --isolate each case has a process
 * of its own and both pass: the recorded worker of each case is what tells the two apart.
 */
#include "check.h"
#include "collector.h"

namespace vtest_suite
{

namespace
{

int leaked = 0;

char *judge(void *, const Instance &instance)
{
    int index = instance.index;
    if (index == 0) {
        leaked = 1;
        return nullptr;
    }
    if (leaked)
        return text_dup("state left behind by the previous case");
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    collector.test("leak-set");
    collector.test("leak-read");
    return collector_run("probe-leak", collector, judge, nullptr, o, true);
}

Suite leak_suite = {
    .name = "probe-leak",
    .about =
        "child of s1-acceptance: a case that sees the previous case's state",
    .run = run_suite,
    .probe = true};
SuiteRegistration leak_registration(&leak_suite);

} // namespace

} // namespace vtest_suite
