/*
 * The probe-env suite: two cases that look at VCC_SYNTAX_RELEASE_CHECK (a presence switch: set to anything, even "0", it is on).
 * `expect-unset` fails when it is there, `expect-set` when it is not.  Children of s1-acceptance, which runs them as
 * steps of named runs and contaminates the parent's environment; `vtest` leaves the suite out.
 */
#include "check.h"
#include "collector.h"
#include <stdlib.h>

namespace vtest_suite
{

namespace
{

char *judge(void *, const Instance &instance)
{
    int index = instance.index;
    const char *value = getenv("VCC_SYNTAX_RELEASE_CHECK");
    if (index == 0 && value)
        return text_format(
            "VCC_SYNTAX_RELEASE_CHECK is set (%s) where the step has none",
            value);
    if (index == 1 && !value)
        return text_dup(
            "VCC_SYNTAX_RELEASE_CHECK is not set where the step sets it");
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    collector.test("expect-unset");
    collector.test("expect-set");
    return collector_run("probe-env", collector, judge, nullptr, o, false);
}

Suite env_suite = {.name = "probe-env",
                   .about =
                       "child of s1-acceptance: where a presence switch is set",
                   .run = run_suite,
                   .probe = true};
SuiteRegistration env_registration(&env_suite);

} // namespace

} // namespace vtest_suite
