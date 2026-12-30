/*
 * link-time.h: the job that a unit's object carries, for the link to run
 * (vroom/link-time.h runs it).
 *
 * Purpose: a job without its source: the choices that the code generator reads.
 * Boundary: what is in the object beside it is codegen/link-unit.h's.
 */
#ifndef VCC_VROOM_LINK_TIME_H
#define VCC_VROOM_LINK_TIME_H

#include "common/buffer.h"
#include "vroom/plan.h"

namespace vroom
{

/* for job_read.  Names no output and no header: the same source gives the same
   object wherever its files are, but for -g */
void link_job_write(const CompileJob &job, common::Buffer &bytes);

} // namespace vroom
#endif
