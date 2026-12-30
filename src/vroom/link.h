/*
 * link.h: one link, from a job to its result.
 *
 * Purpose: what Session::link does, apart from the session.
 * Boundary: the linking is ld/'s and platform/'s; here are the job's words for
 * them (ld/link-options.h), the objects in memory, the messages and which files were
 * read.
 */
#ifndef VCC_VROOM_LINK_JOB_H
#define VCC_VROOM_LINK_JOB_H

#include "vroom/plan.h"
#include "vroom/result.h"

namespace vroom
{

/* `threads`: an ELF link's; 0: the budget.  `objects`: by input; every CompiledInput has one.  `shared_is_whole` becomes
   false when no link may be run in this process any more */
[[nodiscard]] LinkResult link_run(const LinkJob &job,
                                  common::VspanRange<const LinkObject> objects,
                                  uint32_t threads, bool &shared_is_whole);

} // namespace vroom
#endif
