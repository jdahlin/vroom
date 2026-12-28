/*
 * What the host CPU can run, for suites that execute generated code: cpuid for each feature, xgetbv for the
 * registers the OS saves (AVX, AVX-512 and AMX state); on arm64 Linux AT_HWCAP (sve).  Names are LLVM's feature names as the instruction and
 * stencil tables spell them; a list is comma separated and every member is required, a member "a|b" is either.  A name this file does not
 * know, or one whose instructions fault in user mode (invpcid, wbnoinvd, xsaves, shstk, uintr, kl, usermsr),
 * is absent: such a program is compiled and checked, never run.
 *
 * Two options make a missing or a wrongly claimed feature reproducible on any machine (no environment variable):
 *   --cpu-mask avx512f,gfni   pretend these (and what lists them) are absent: the suites skip them
 *   --cpu-claim gfni          pretend a feature is present: the program runs and its fault or hang is reported
 */
#ifndef VCC_BIN_VTEST_HOST_CPU_H
#define VCC_BIN_VTEST_HOST_CPU_H

namespace vtest_suite
{

/* the options' lists (null: none), set once before the suite runs */
void host_cpu_override(const char *mask, const char *claim);

/* every feature of a comma-separated list is usable here (the empty list is) */
bool host_cpu_has_features(const char *list);

/* the first feature of the list that is not usable, else null (a pointer into a static buffer) */
const char *host_cpu_first_missing(const char *list);

} // namespace vtest_suite

#endif
