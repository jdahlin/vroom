/*
 * job-boundary.h: where a layer that cannot go on lands.
 *
 * Purpose: the layers end a job by a jump (common/fail.h), which runs no
 * destructor.  This is the one place that makes a status of it.
 * Boundary: knows no layer.  What `work` has to give back is its caller's,
 * outside of the call.
 */
#ifndef VCC_VROOM_JOB_BOUNDARY_H
#define VCC_VROOM_JOB_BOUNDARY_H

#include <stdint.h>

namespace vroom
{

/* ByFailure: a limit, or no memory */
enum class Ended : uint8_t { ByReturn, ByFailure, ByBug };

struct JobLabel {
    int messages = -1; /* the descriptor that a layer's last words go to */
    const char *name = nullptr; /* the job, in them */
};

struct JobEnd {
    Ended how = Ended::ByReturn;
    /* a jump left a lock of the process behind (it is released): what that
       lock guards may be in any state */
    bool held_lock = false;
};

/* work(context), with a place to jump to */
[[nodiscard]] JobEnd job_guarded(void (*work)(void *), void *context,
                                 const JobLabel &label);

} // namespace vroom
#endif
