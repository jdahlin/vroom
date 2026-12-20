/* s1-acceptance runs these probes in child workers. */
#include "check.h"
#include "collector.h"
#include "tests/outcomes.h"

namespace vtest_suite
{

namespace
{

char *judge(void *, const Instance &instance)
{
    const char *failure =
        outcome_probes[static_cast<size_t>(instance.index)].run();
    if (failure)
        return text_dup(failure);
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    for (const OutcomeProbe &probe : outcome_probes) {
        Test &test = collector.test(probe.id);
        if (probe.timeout_ms)
            test.timeout(probe.timeout_ms);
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
