/*
 * The run archive's metadata (doc/SEP-3.md, "One metadata format"): one JSON object per line in
 * DIR/run.jsonl, versioned, with contiguous sequence numbers from zero.  A run is complete only when its
 * last record is an `end` with "complete":true; a missing end, a truncated line or a gap in the sequence
 * makes it incomplete, whatever the cases say.  The supervisor writes it (a worker never builds JSON).
 */
#ifndef VCC_BIN_VTEST_RUN_RECORD_H
#define VCC_BIN_VTEST_RUN_RECORD_H

#include "suite.h"
#include <stdio.h>
#include <stdint.h>

namespace vtest_suite
{

/* the CPU model of this host ("" where unknown) */
char *host_cpu_model();

struct RunRecord {
    FILE *file = nullptr;
    int sequence = 0;
    int incidents = 0; /* `incident` records so far */
    int pending_incident =
        0; /* the next result belongs to this incident (0: none) */
    const char *directory = nullptr;
    const char *program =
        nullptr; /* the next result says where the program ran (inprocess or process) */
};

/* the command line of this vtest (argv[0] included), kept for the `run` header */
void run_record_command(int argc, char **argv);

/* DIR/run.jsonl with the `run` header; false (and the record unusable) when the file cannot be made */
bool run_record_open(RunRecord *r, const char *directory, const char *suite,
                     const char *level, uint64_t seed);
/* a process died or could not run: an `incident` record (number, cause); the next result names it, so that the cases
   it took down link to one cause */
void run_record_incident(RunRecord *r, const char *cause,
                         const char *evidence = nullptr);
/* Terminal progress (SEP-3 S2, "Terminal output"): what the user sees while a run goes on; it never changes capture,
   scheduling or the archive.  dots: one character per completed case (. PASS, s SKIP, u UNSUPPORTED, x XFAIL, X XPASS,
   F FAIL, E ERROR, C CRASH, T TIMEOUT, - NOT-RUN); verbose: one line per case with its outcome, id, duration and reason.
   Every result passes through run_record_result, so every suite path reports.  false for a mode that is not built. */
enum class ProgressMode { Quiet, Dots, Verbose };
bool progress_configure(const char *mode, bool verbose);
void progress_finish(); /* ends the dots line before the summary */
/* the columns of the terminal on stderr (stdout when that is not one), 80 when neither is */
int terminal_width();
/* append each case's progress character to PATH instead of printing it (`vtest` reads it from its children) */
void progress_file_set(const char *path);
void progress_suspend(); /* a fatal-signal handler is running: print nothing from here */
/* a case began on WORKER (-1: unknown), before its result; order is the dispatch order of the run */
void run_record_start(RunRecord *r, const char *id, int worker);
/* one selected case, before anything runs */
void run_record_case(RunRecord *r, const char *id);
/* its terminal outcome: PASS, FAIL, XFAIL, XPASS or NOT-RUN; stage and detail may be null */
void run_record_result(RunRecord *r, const char *id, const char *outcome,
                       const char *stage, double milliseconds,
                       const char *detail);
/* a payload kept as a file of the archive (files/N-NAME) and named by an `attach` record of case ID: the bytes the case
   produced or expected.  Its path, size and SHA-256 are in the record; the bytes are not in the stream. */
void run_record_attach(RunRecord *r, const char *id, const char *name,
                       const void *bytes, size_t length,
                       const char *source_path = nullptr);
/* inputs whose text may not leave the checkout (work/spec: no redistribution licence): the archive keeps their path and
   digest and an omission reason, never their bytes, in an attachment or a detail */
bool run_record_restricted(const char *path);
/* the last record; the file is closed.  complete: teardown and the suite's assertions finished */
/* false when the archive could not be written completely (reported on stderr) */
bool run_record_end(RunRecord *r, bool complete);

/* one result record, strings unescaped (malloc'ed; stage and detail may be null) */
struct RunResult {
    char *id = nullptr, *outcome = nullptr, *stage = nullptr, *detail = nullptr;
    int incident = 0; /* the incident record that explains it, else 0 */
    double milliseconds = 0;
};

/* what a reader found: counts by outcome and whether the stream can be trusted */
struct RunSummary {
    int cases = 0, results = 0;
    int attachments = 0, incidents = 0, starts = 0;
    int pass = 0, fail = 0, xfail = 0, xpass = 0, not_run = 0;
    bool complete =
        false; /* a valid `end` with "complete":true and nothing wrong before it */
    common::vector<RunResult> results_list;
    char *suite = nullptr, *level = nullptr; /* from the header */
    char *cwd = nullptr,
         *tool_digest =
             nullptr; /* where it ran; the digest of the vtest that ran it */
    common::vector<char *> command; /* argv of the run, from the header */
    common::vector<char *>
        environment; /* the managed variables as the run had them: NAME=VALUE, or !NAME when unset */
    common::vector<char *> failures; /* "id [stage] detail" of each FAIL */
    char *problem =
        nullptr; /* the first thing wrong, with its line, else null (malloc'ed) */
};

/* read DIR/run.jsonl without running anything; false when it cannot be read at all */
bool run_record_read(const char *directory, RunSummary *summary);

/* `vtest --report DIR --junit-xml FILE`: JUnit XML derived from the archive alone (no compiler runs).  FAIL and XPASS are
   failures; ERROR, CRASH and TIMEOUT errors; XFAIL, SKIP, UNSUPPORTED and NOT-RUN skipped entries with their disposition.
   An archive that is not complete gets an extra error case, so an interrupted run cannot look green.  0 written, 2 unreadable. */
int run_record_report(int argc, char **argv);

/* `vtest --rerun DIR --case ID`: run that one case again as recorded and compare: 0 it passes now, 1 the recorded failure
   reproduced (same outcome and stage), 2 a different outcome or no usable answer */
/* the xxh3 digest of this running vtest, as the header of an archive records it */
char *run_record_tool_digest();

int run_record_rerun(int argc, char **argv);

/* `vtest --prune PARENT --keep N`: remove the oldest run archives below PARENT (a subdirectory with a run.jsonl) beyond the N
   newest; a run without an end record (still active) and one holding a file named `pinned` stay.  Prints what it removed. */
int run_record_prune(int argc, char **argv);

/* `vtest --show DIR [--failed]`: inspect an archive without running anything; 0 complete and green, 1 a failure, 2 incomplete or unreadable */
int run_record_show(int argc, char **argv);

} // namespace vtest_suite

#endif
