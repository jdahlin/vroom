/* random functions in VIR's text form, for the suites that run them before and after passes (suite-vir-random.cpp) */
#pragma once
#include <stdio.h>

namespace vtest_suite
{

/* the unit's `vir`, `target` (x86_64-linux or arm64-linux), `extern` and `sig` lines */
void functions_begin(FILE *out, const char *target);
/* `@fNUMBER`, the same for the same seed on every host.  It has no undefined behaviour on any arguments, so that every
   run is compared: a division's divisor is odd, an index is masked, a count is small. */
void function_write(FILE *out, int number, unsigned long long seed);

} // namespace vtest_suite
