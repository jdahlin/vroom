/* sema2-inventory.h: what -fsema2 refused (doc/PLAN-sema2-recovery.md, SR3).  The sema2 and sema2-programs suites
   read the refusals out of each compile's diagnostics and, under --inventory DIR, write DIR/SUITE.tsv; DIR/report.txt
   ranks the refusal sites of every SUITE.tsv there.  A report of a run, never a list a test is judged against. */
#ifndef VTEST_SEMA2_INVENTORY_H
#define VTEST_SEMA2_INVENTORY_H

#include "suite.h"

namespace vtest_suite
{

struct Refusal {
    char *file = nullptr; /* from the checkout when below it, else absolute */
    int line = 0, column = 0;
    char *subclause = nullptr;
    char *description = nullptr; /* what sema2 does not analyse */
};

enum class UnitStatus : uint8_t {
    NotRun, /* (not selected) */
    Analysed,
    Refused,
    Rejected, /* diagnosed errors and no refusal */
    NotParsed,
    Internal /* the compiler failed: its refusals are still listed */
};

/* one translation unit's compile */
struct InventoryUnit {
    const char *name = nullptr;    /* the translation unit */
    const char *program = nullptr; /* the program or test it is of */
    UnitStatus status = UnitStatus::NotRun;
    Array<Refusal> refusals;
    Array<char *> gaps;
    Array<char *> byte_rows; /* validated compiler records */
};

/* every refusal in a compile's diagnostics, in their order; `directory` is where it was compiled, `root` the
   checkout */
void refusals_read(const char *diagnostics, const char *directory,
                   const char *root, Array<Refusal> *out);

void gaps_read(const char *diagnostics, const char *directory, const char *root,
               Array<char *> *out);
void bytes_read(const char *diagnostics, Array<char *> *out);
char *bytes_rows(const Array<const InventoryUnit *> &units);

/* a compile's status from its exit status and diagnostics */
UnitStatus unit_status(int status, const char *diagnostics, bool refused);

/* writes DIRECTORY/SUITE.tsv from `units` and DIRECTORY/report.txt from the SUITE.tsv files there, and prints the
   top of the report; `partial`: a selection of the suite ran.  0, or 1 with a message */
int inventory_write(const char *directory, const char *suite,
                    const Array<const InventoryUnit *> &units, bool partial);

/* the report of the TSV texts (several suites' rows one after another); malloc'ed */
char *inventory_report(const char *tsv, int top);

/* the rows of `units` as the TSV has them; malloc'ed */
char *inventory_rows(const char *suite,
                     const Array<const InventoryUnit *> &units);

} // namespace vtest_suite

#endif
