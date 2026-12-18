/*
 * The probe-fault suite: one program that faults (src/test/probe-fault/segv.c), built and run by the in-process
 * loader (child of s1-acceptance, which reads the machine state the archive keeps; `vtest all` leaves it out).
 */
#include "collect.h"

namespace vtest_suite
{

namespace
{

void collect_fault(const Host &h, const Options &o, Collected *out)
{
    Array<char *> flags;
    flags.add() = text_dup("-O0");
    static Array<SkipEntry> no_skips;
    table_case_add(h, o, out, no_skips, "probe-fault", "segv",
                   text_format("%s/src/test/probe-fault/segv.c", h.source_root),
                   flags);
}

Suite fault_suite = {.name = "probe-fault",
                     .about = "child of s1-acceptance: a program that faults",
                     .collect = collect_fault,
                     .native_c = true,
                     .probe = true};
SuiteRegistration fault_registration(&fault_suite);

} // namespace

} // namespace vtest_suite
