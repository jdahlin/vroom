/* Each probe runs its C main in a worker so signals, exit and hangs reach the supervisor. */
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "outcome-probes.h"
#include "vtest-probes.h"
#include <array>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

namespace vtest_suite
{

const char *collect_outcome_probes(const Host &host,
                                   common::vector<OutcomeProbe> &probes)
{
    for (const CompiledProbe &compiled : compiled_probes) {
        OutcomeProbe &probe = probes.emplace_back();
        probe.file = compiled.file;
        probe.id = compiled.id;
        probe.run = compiled.run;
        char *path = text_format("%s/src/test/vtest-outcomes/%s",
                                 host.source_root, probe.file);
        size_t length = 0;
        char *source = file_text(path, &length);
        if (!source)
            return text_format("cannot read %s", path);
        probe.expected = directive_text(source, "vtest-outcome");
        if (!probe.expected || !*probe.expected)
            return text_format("%s: missing vtest-outcome", path);
        if (char *value = directive_text(source, "vtest-timeout-ms")) {
            char *end = nullptr;
            errno = 0;
            long ms = strtol(value, &end, 10);
            if (errno || *end || ms <= 0 || ms > INT_MAX)
                return text_format("%s: invalid vtest-timeout-ms: %s", path,
                                   value);
            probe.timeout_ms = static_cast<int>(ms);
        }
        free(source);
    }
    return nullptr;
}

namespace
{

char *judge(void *data, const Instance &instance)
{
    auto &probes = *static_cast<common::vector<OutcomeProbe> *>(data);
    if (probes[instance.index].run())
        return text_dup("fails on purpose");
    return nullptr;
}

int run_suite(const Host &host, const Options &o)
{
    common::vector<OutcomeProbe> probes;
    if (const char *error = collect_outcome_probes(host, probes)) {
        fprintf(stderr, "probe-outcomes: %s\n", error);
        return 2;
    }
    Collector collector;
    for (const OutcomeProbe &probe : probes) {
        Test &test = collector.test(probe.id);
        if (probe.timeout_ms)
            test.timeout(probe.timeout_ms);
    }
    return collector_run("probe-outcomes", collector, judge, &probes, o, true);
}

Suite probe_suite = {.name = "probe-outcomes",
                     .about = "child of s1-acceptance: one case per outcome",
                     .run = run_suite,
                     .probe = true};
SuiteRegistration probe_registration(&probe_suite);

} // namespace

} // namespace vtest_suite
