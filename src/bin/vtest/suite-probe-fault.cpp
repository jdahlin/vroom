/*
 * The probe-fault suite: one program that faults (src/test/probe-fault/segv.c), built and run by the in-process
 * loader (child of s1-acceptance, which reads the machine state the archive keeps; `vtest` leaves it out).
 */
#include "collect.h"
#include "collector.h"

namespace vtest_suite
{

namespace
{

void collect_fault(const Host &h, const Options &o, Collected *out)
{
    static common::vector<SkipEntry> no_skips;
    Collector collector;
    collector.skip_table(&no_skips);
    collector.test("segv")
        .source(text_format("%s/src/test/probe-fault/segv.c", h.source_root))
        .native({"-O0"});
    collector_cases("probe-fault", collector, h, o, out);
}

Suite fault_suite = {.name = "probe-fault",
                     .about = "child of s1-acceptance: a program that faults",
                     .collect = collect_fault,
                     .native_c = true,
                     .probe = true};
SuiteRegistration fault_registration(&fault_suite);

} // namespace

} // namespace vtest_suite
