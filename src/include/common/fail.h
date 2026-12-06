/*
 * The one way the library and its callers stop.
 *
 *   vjob_fail(message)   bad input, a limit or out of memory: the job ends with a
 *                        diagnostic.  The message goes to vjob_fail_fd (the job's
 *                        diagnostics; vccd: the client's stderr, and the server's
 *                        log too), then control leaves through the job's jump
 *                        buffer vjob_jb (the driver sets it around a translation
 *                        unit).  Without a job (a standalone tool, a thread that
 *                        has none) the process exits with status 1.
 *   vjob_fail_errno(w)   the same with "w: strerror(errno)" (a failed mmap)
 *   vjob_fail_table_full(message)
 *                        the same, for a server-wide table or region that is full:
 *                        also sets vtables_full, so that vccd restarts when idle
 *   vout_of_memory()     vjob_fail("out of memory")
 *   VBUG(message)        an internal inconsistency (a bug in vcc, not in the
 *                        input): "vcc: internal error: FILE:LINE: message" and
 *                        the job's name, then out through the job's jump buffer
 *                        like vjob_fail, with job_internal_error set (the
 *                        driver then ends with kInternalErrorStatus, 70, not 1)
 *                        and the server marked damaged (tables_full: vccd
 *                        restarts when idle).  Without a job the process exits
 *                        with that status.
 *   VCHECK(condition)    VBUG("check failed: condition") when it is false, in
 *                        every build
 *
 * Nothing in the library calls abort(), and only fail.cpp exit(), or prints an error.
 * A scope that holds a VAUTO* or VLOCK resource must not call anything that
 * can vjob_fail (scoped-cleanup.h).
 */
#ifndef VCC_COMMON_FAIL_H
#define VCC_COMMON_FAIL_H

#include <setjmp.h>
#include <atomic>

namespace common
{

extern _Thread_local jmp_buf *job_jb; /* the job's exit, NULL outside a job */
extern _Thread_local int
    job_fail_fd; /* where vjob_fail reports: the job's diagnostics (2) */
extern _Thread_local const char
    *job_name; /* what the job compiles (messages) */
extern _Thread_local bool
    job_internal_error; /* the job ended in VBUG: its status is 70 */
/* the exit status of vcc when it is wrong, not the program (sysexits' EX_SOFTWARE) */
inline constexpr int internal_error_status = 70;
/* the status a job that was left through job_jb ends with, and the flag cleared */
int job_failure_status();
extern std::atomic<int>
    tables_full; /* set once a server-wide table was found full (vccd restarts) */

__attribute__((noreturn, cold)) void job_fail(const char *message);
__attribute__((noreturn, cold)) void job_fail_errno(const char *what);
__attribute__((noreturn, cold)) void job_fail_table_full(const char *message);
__attribute__((noreturn, cold)) void out_of_memory();
__attribute__((noreturn, cold)) void vbug(const char *file, int line,
                                          const char *message);
#define VBUG(message) common::vbug(__FILE__, __LINE__, (message))
#define VCHECK(condition)                                                      \
    do {                                                                       \
        if (!(condition)) [[unlikely]]                                         \
            VBUG("check failed: " #condition);                                 \
    } while (0)

} // namespace common
#endif
