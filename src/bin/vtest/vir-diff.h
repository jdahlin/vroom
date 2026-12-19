/*
 * The complete diff form of a VIR pass fixture (doc/SEP-3.md, S3 "VIR transformations"): one text in which a
 * line starting `-` belongs to the input alone, a line starting `+` to the expected output alone, and any other
 * line to both; only the marker is stripped.  The legacy form is the input, a line `; ---`, the expected output.
 * `vir_diff_make` spells the common lines once; `vir_diff_project` is the one reader (a line is never a marker
 * by accident: a legacy line that starts `-` or `+` cannot be converted, and `vir_diff_make` says so).
 */
#ifndef VCC_BIN_VTEST_VIR_DIFF_H
#define VCC_BIN_VTEST_VIR_DIFF_H

#include "suite.h"

namespace vtest_suite
{

/* the legacy fixture split at its `; ---` line: false when there is not exactly one */
bool vir_legacy_split(const char *text, char **input, char **expected,
                      char **error);
/* false with `*error` when a line of either side starts with `-` or `+` */
bool vir_diff_make(const char *input, const char *expected, char **diff,
                   char **error);
/* the two projections; false with `*error` ("line N: ...") for an empty diff */
bool vir_diff_project(const char *diff, char **input, char **expected,
                      char **error);

} // namespace vtest_suite

#endif
