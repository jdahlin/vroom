/*
 * archive.h: one archive, from a job to its result.
 *
 * Purpose: what Session::archive does, apart from the session.
 * Boundary: makes an archive of all its members, as `ar qcsD` of a file that is
 * not there.  It never changes one that is, and takes none apart.
 */
#ifndef VCC_VROOM_ARCHIVE_JOB_H
#define VCC_VROOM_ARCHIVE_JOB_H

#include "vroom/plan.h"
#include "vroom/result.h"
#include "vroom/stop.h"

namespace vroom
{

[[nodiscard]] ArchiveResult archive_run(const ArchiveJob &job,
                                        const StopFlag *stop);

} // namespace vroom
#endif
