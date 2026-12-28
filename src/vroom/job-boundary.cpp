/* job-boundary.cpp: the end of a job that a layer gave up (job-boundary.h). */
#include "job-boundary.h"

#include <setjmp.h>

#include "common/fail.h"
#include "port/sync.h"

namespace vroom
{

/* (no object with a destructor may live here: a jump runs none) */
JobEnd job_guarded(void (*work)(void *), void *context, const JobLabel &label)
{
    jmp_buf exit;
    const common::JobContext before = common::job_context_get();
    const int held = port::mutexes_held();
    if (setjmp(exit)) {
        const bool is_bug =
            common::job_failure_status() == common::internal_error_status;
        const bool held_lock = port::mutexes_held() > held;
        port::mutexes_release(held);
        common::job_context_set(before);
        return {.how = is_bug ? Ended::ByBug : Ended::ByFailure,
                .held_lock = held_lock};
    }
    common::job_context_set({.exit = &exit,
                             .fail_fd = label.messages,
                             .name = label.name,
                             .fail_echoes = false});
    work(context);
    common::job_context_set(before);
    /* (a part that ran on another thread, or was tried) */
    if (common::job_internal_error) {
        common::job_failure_status();
        return {.how = Ended::ByBug};
    }
    return {};
}

} // namespace vroom
