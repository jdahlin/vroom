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
#include <string_view>

#include "common/allocator.h"
#include "common/vector.h"
#include "vroom/diagnostic.h"
#include "vroom/storage.h"

namespace vroom
{

/* The files a job's result depends on: with the job itself, all that a build
   system needs to know whether to run it again */
struct Dependencies {
    Storage storage;
    common::Owned<common::vector<std::string_view>> read; /* in first use */
    /* paths that were looked for and had no file: one appearing there changes
       the result, which a depfile cannot say */
    common::Owned<common::vector<std::string_view>> absent;
};

struct CompileResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    Dependencies dependencies;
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
