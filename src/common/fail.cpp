/*
 * How a job, or a tool, stops (common/fail.h): the message, then the job's
 * jump buffer or exit.  The only abort() and exit() of the library.
 */
#include <array>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common/fail.h"

namespace common
{

_Thread_local jmp_buf *job_jb;
_Thread_local int job_fail_fd = 2;
std::atomic<int> tables_full;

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
    std::atomic_store(&common::tables_full, 1);
    common::job_fail(message);
}

void out_of_memory()
{
    common::job_fail("out of memory");
}

void vbug(const char *file, int line, const char *message)
{
    fprintf(stderr, "vcc: internal error: %s:%d: %s\n", file, line, message);
    abort();
}

} // namespace common
