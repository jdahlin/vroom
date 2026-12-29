/*
 * How a job, or a tool, stops (common/fail.h): the message, then the job's
 * jump buffer or exit.  The only exit() of the library; nothing aborts.
 */
#include <array>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/fail.h"

namespace common
{

static void print_nothing(int, const char *, const char *)
{
}
static int no_locks_held()
{
    return 0;
}
static void release_no_locks(int)
{
}
static constinit FailureHost failure_host = {.print = print_nothing,
                                             .locks_held = no_locks_held,
                                             .locks_release = release_no_locks};

void failure_host_set(const FailureHost &host)
{
    failure_host = host;
}

thread_local jmp_buf *job_jb;
thread_local int job_fail_fd = 2;
thread_local bool job_fail_echoes = true;
thread_local const MessageSink *job_messages;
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
    return {.exit = job_jb,
            .fail_fd = job_fail_fd,
            .name = job_name,
            .fail_echoes = job_fail_echoes,
            .messages = job_messages};
}

void job_context_set(const JobContext &context)
{
    job_jb = context.exit;
    job_fail_fd = context.fail_fd;
    job_name = context.name;
    job_fail_echoes = context.fail_echoes;
    job_messages = context.messages;
}

bool job_try(JobPart *part, void *arg)
{
    jmp_buf *const outer = job_jb;
    const int held = failure_host.locks_held();
    jmp_buf here;

    if (!outer) {
        part(arg);
        return true;
    }
    if (setjmp(here)) {
        failure_host.locks_release(held);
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
    if (job_messages) {
        job_messages->take(job_messages->context, {.text = message});
    } else {
        failure_host.print(common::job_fail_fd, "vcc: error: ", message);
        if (common::job_fail_fd != 2 &&
            common::job_fail_echoes) /* (the server's log too) */
            failure_host.print(2, "vcc: error: ", message);
    }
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
                 "%s:%d: %s (compiling %s; this is a bug "
                 "in vcc, not in the program)",
                 file, line, message, job_name);
    else
        snprintf(text.data(), text.size(), "%s:%d: %s (this is a bug in vcc)",
                 file, line, message);
    if (job_messages)
        job_messages->take(job_messages->context, {.level = MessageLevel::Fatal,
                                                   .id = "vroom-internal-error",
                                                   .text = text.data()});
    else
        failure_host.print(job_fail_fd, "vcc: internal error: ", text.data());
    if (job_jb) {
        job_internal_error = true;
        longjmp(*job_jb, 1);
    }
    exit(internal_error_status);
}

} // namespace common
