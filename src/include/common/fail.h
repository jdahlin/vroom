/*
 * The one way the library and its callers stop.
 *
 *   vjob_fail(message)   bad input, a limit or out of memory: the job ends with a
 *                        diagnostic.  The message goes to vjob_fail_fd (the job's
 *                        diagnostics), then control leaves through the job's jump
 *                        buffer vjob_jb (the driver sets it around a translation
 *                        unit).  Without a job (a standalone tool, a thread that
 *                        has none) the process exits with status 1.
 *   vjob_fail_errno(w)   the same with "w: strerror(errno)" (a failed mmap)
 *   vjob_fail_table_full(message)
 *                        the same, for a server-wide table or region that is full
 *   vout_of_memory()     vjob_fail("out of memory")
 *   VBUG(message)        an internal inconsistency (a bug in vcc, not in the
 *                        input): "vcc: internal error: FILE:LINE: message" and
 *                        the job's name, then out through the job's jump buffer
 *                        like vjob_fail, with job_internal_error set (the
 *                        driver then ends with kInternalErrorStatus, 70, not 1).  Without a job the process exits
 *                        with that status.
 *   VCHECK(condition)    VBUG("check failed: condition") when it is false, in
 *                        every build
 *
 *   job_try(fn, arg)     fn(arg) with an exit of its own: false when the job
 *                        failed in it (the message is written, the mutexes it
 *                        took are given back: port/sync.h), and the caller
 *                        puts its own state right before job_leave(), which goes
 *                        on out through the job's exit.  Without a job it is
 *                        fn(arg): a failure ends the process.
 *   JobContext           the thread-locals below as one value, for a thread that
 *                        does a part of another's job (port/task.cpp)
 *
 * Nothing in the library calls abort(), and only fail.cpp exit(), or prints an error.
 * A scope that holds a scoped resource (common/scoped-cleanup.h) must not call anything that
 * can vjob_fail (scoped-cleanup.h).
 */
#ifndef VCC_COMMON_FAIL_H
#define VCC_COMMON_FAIL_H

#include "common/attributes.h"
#include "common/message.h"
#include <setjmp.h>
#include <atomic>

namespace common
{

extern thread_local jmp_buf *job_jb; /* the job's exit, NULL outside a job */
extern thread_local int
    job_fail_fd; /* where vjob_fail reports: the job's diagnostics (2) */
/* also on the process's own error output, for a server's log */
extern thread_local bool job_fail_echoes;
/* who takes the message in place of job_fail_fd, or null.  Nothing can be
   relied on then, memory least: it keeps the text and allocates nothing */
extern thread_local const MessageSink *job_messages;
extern thread_local const char *job_name; /* what the job compiles (messages) */
extern thread_local bool
    job_internal_error; /* the job ended in VBUG: its status is 70 */
/* the exit status of vcc when it is wrong, not the program (sysexits' EX_SOFTWARE) */
inline constexpr int internal_error_status = 70;
/* the status a job that was left through job_jb ends with, and the flag cleared */
int job_failure_status();

struct JobContext {
    jmp_buf *exit = nullptr;
    int fail_fd = 2;
    const char *name = nullptr;
    bool fail_echoes = true;
    const MessageSink *messages = nullptr;
};
JobContext job_context_get();
void job_context_set(const JobContext &context);

/*
 * What a failure needs from the host, which this module does not know: port
 * installs it before main (port/failure.cpp).  Until then a failure prints
 * nothing and ends with its status.
 */
struct FailureHost {
    void (*print)(int fd, const char *label, const char *message); /* a line */
    int (*locks_held)();              /* how many locks this thread holds */
    void (*locks_release)(int count); /* the ones taken since it held `count` */
};
void failure_host_set(const FailureHost &host);

using JobPart = void(void *arg);
bool job_try(JobPart *part, void *arg);
VNORETURN VCOLD void job_leave();

VNORETURN VCOLD void job_fail(const char *message);
VNORETURN VCOLD void job_fail_errno(const char *what);
VNORETURN VCOLD void job_fail_table_full(const char *message);
VNORETURN VCOLD void out_of_memory();

/* what malloc, calloc or realloc returned; none: the job fails */
inline void *allocated(void *p)
{
    if (!p)
        out_of_memory();
    return p;
}
VNORETURN VCOLD void vbug(const char *file, int line, const char *message);
/* (not __FILE__: the directories are the build's, and a header that names its
   path is another to each file that spells it otherwise.  MSVC has no such
   macro) */
#ifdef __FILE_NAME__
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the line of its caller
#define VBUG(message) common::vbug(__FILE_NAME__, __LINE__, (message))
#else
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the line of its caller
#define VBUG(message) common::vbug(__FILE__, __LINE__, (message))
#endif
#define VCHECK(condition)                                                      \
    do {                                                                       \
        if (!(condition)) [[unlikely]]                                         \
            VBUG("check failed: " #condition);                                 \
    } while (0)

} // namespace common
#endif
