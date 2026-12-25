/*
 * How a job, or a tool, stops (common/fail.h): the message, then the job's
 * jump buffer or exit.  The only exit() of the library; nothing aborts.
 */
#include "port/fd.h"
#include "port/sync.h"
#include <array>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/fail.h"

namespace common
{

thread_local jmp_buf *job_jb;
thread_local int job_fail_fd = 2;
thread_local const char *job_name;
thread_local bool job_internal_error;

int job_failure_status()
{
    if (!job_internal_error)
        return 1;
    job_internal_error = false;
    return internal_error_status;
}

JobContext job_context_get()
{
    return {.exit = job_jb, .fail_fd = job_fail_fd, .name = job_name};
}

void job_context_set(const JobContext &context)
{
    job_jb = context.exit;
    job_fail_fd = context.fail_fd;
    job_name = context.name;
}

bool job_try(JobPart *part, void *arg)
{
    jmp_buf *const outer = job_jb;
    const int held = port::mutexes_held();
    jmp_buf here;

    if (!outer) {
        part(arg);
        return true;
    }
    if (setjmp(here)) {
        port::mutexes_release(held);
        job_jb = outer;
        return false;
    }
    job_jb = &here;
    part(arg);
    job_jb = outer;
    return true;
}

void job_leave()
{
    if (job_jb)
        longjmp(*job_jb, 1);
    exit(job_failure_status());
}

void job_fail(const char *message)
{
    dprintf(common::job_fail_fd, "vcc: error: %s\n", message);
    if (common::job_fail_fd != 2) /* (the server's log too) */
        fprintf(stderr, "vcc: error: %s\n", message);
    if (common::job_jb)
        longjmp(*common::job_jb, 1);
    exit(1);
}

void job_fail_errno(const char *what)
{
    std::array<char, 256> message;

    snprintf(message.data(), sizeof(message), "%s: %s", what, strerror(errno));
    common::job_fail(message.data());
}

void job_fail_table_full(const char *message)
{
    common::job_fail(message);
}

void out_of_memory()
{
    common::job_fail("out of memory");
}

void vbug(const char *file, int line, const char *message)
{
    std::array<char, 1024> text;

    if (job_name)
        snprintf(text.data(), text.size(),
                 "vcc: internal error: %s:%d: %s (compiling %s; this is a bug "
                 "in vcc, not in the program)\n",
                 file, line, message, job_name);
    else
        snprintf(text.data(), text.size(),
                 "vcc: internal error: %s:%d: %s (this is a bug in vcc)\n",
                 file, line, message);
    dprintf(job_fail_fd, "%s", text.data());
    if (job_jb) {
        job_internal_error = true;
        longjmp(*job_jb, 1);
    }
    exit(internal_error_status);
}

} // namespace common
