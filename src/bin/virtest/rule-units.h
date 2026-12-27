/* virtest --rules: small functions the simplifier rewrites, as a dump of the compiler's */
#ifndef VCC_VIRTEST_RULE_UNITS_H
#define VCC_VIRTEST_RULE_UNITS_H

#include <stdio.h>

namespace virtest
{

/* the functions it changed, before and after, on out; a shape of which it changed another number than the shape says,
   or whose text is no VIR, on err.  The number of those. */
int rule_units_write(FILE *out, FILE *err);
/* virtest --loops: the same of the loop passes */
int loop_units_write(FILE *out, FILE *err);

} // namespace virtest

#endif
