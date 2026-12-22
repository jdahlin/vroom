/* cxx-programs.h: cxx-run's programs (src/test/cxx/run), collected for another suite (suite-cxx-run.cpp). */
#ifndef VTEST_CXX_PROGRAMS_H
#define VTEST_CXX_PROGRAMS_H

#include "suite.h"

namespace vtest_suite
{

/* whether a suite takes the program NAME (its file's, without .cpp); null: every program */
using ProgramFilter = bool (*)(const char *name);

/* the programs as cases of SUITE: their flags, units, runtime, expectations and symbols as cxx-run has them */
void cxx_run_collect(const char *suite, const Host &h, const Options &o,
                     ProgramFilter filter, Collected *out);

} // namespace vtest_suite

#endif
