#ifndef VCC_VIRTEST_BINARY_TEST_H
#define VCC_VIRTEST_BINARY_TEST_H

#include "vir/vir.h"

namespace virtest
{

/* u written in the binary form and read back in its place; null, or what went wrong */
const char *binary_round_trip(vir::Unit *u);
int binary_selftest();

} // namespace virtest
#endif
