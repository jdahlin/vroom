/*
 * result.h: what a job gives back.
 *
 * Purpose: everything a caller may act on after a job, without reading what
 * the job printed or parsing the depfile it wrote.
 * Boundary: facts of one job.  What to do about them (print, retry, rebuild) is
 * the caller's.  A result owns all it holds and refers to no job or session.
 */
#ifndef VCC_VROOM_RESULT_H
#define VCC_VROOM_RESULT_H

#include <stdint.h>

#include "common/allocator.h"
#include "common/vector.h"
#include "vroom/diagnostic.h"
#include "vroom/files.h"

namespace vroom
{

struct CompileResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    Dependencies dependencies;
    /* the job's time is in the output: a cache must not keep it */
    bool time_used = false;
    /* the main output's bytes, when the job named no file for it */
    common::Owned<common::vector<uint8_t>> output;
};

struct LinkResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    Dependencies dependencies;
};

struct ArchiveResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
};

} // namespace vroom
#endif
