// The cxx-sema suite's claim checks: v++'s -fcxx-dump=declaration-claims and type-claims against clang's canonical types
// recorded in src/test/cxx/sema/clang-types-SUITE.tsv (bench/cxx-sema-snapshot.py).  No clang runs.
#ifndef VCC_BIN_VTEST_SEMA_CLAIMS_H
#define VCC_BIN_VTEST_SEMA_CLAIMS_H

#include "suite.h"

namespace vtest_suite
{

/* one claim that does not hold: the failure kind ("claims", "types") and its text */
struct ClaimFailure {
    const char *kind = nullptr;
    char *text = nullptr;
};

/* what the checks counted, for the suite's summary */
struct ClaimCounts {
    int verified = 0, refuted = 0, unchecked = 0, unrecorded = 0;
};

/* read every clang-types-*.tsv below DIR; false when none can be read */
bool claims_load(const char *dir);

/* The claims of one run (the test's relative path, its options as clang-oracle.tsv writes them, the file's
   name) in v++'s two sections: declaration-claims and type-claims.  error_lines: the lines clang has an error in.
   Failures are appended to *out. */
void claims_check(const char *rel, const char *opts, const char *name,
                  const char *declarations, const char *types,
                  const Array<int> &error_lines, Array<ClaimFailure> *out,
                  ClaimCounts *counts);

/* a claim as the clang type it says, in clang's spelling of a canonical type (tests, selftest) */
char *claim_as_clang(const char *claim);

/* the names an ELF64 object defines, one per line (llvm-nm --defined-only --just-symbol-name); null if unreadable */
char *object_defined_names(const char *path);

} // namespace vtest_suite

#endif
