/*
 * serialize.h: a job as bytes, and back.
 *
 * Purpose: one stable form of a job for the three that need it: a worker
 * process is sent it, a result cache takes its digest as key, and a precompiled
 * header records what it was made with.
 * Boundary: the job's fields and nothing else: no path is resolved and no file
 * looked at, so equal bytes mean the same request, not the same inputs (a cache
 * adds the digests of the dependencies).  The bytes are for the same build of
 * vroom: a version is checked, and there is no compatibility between versions.
 */
#ifndef VCC_VROOM_SERIALIZE_H
#define VCC_VROOM_SERIALIZE_H

#include <stdint.h>

#include "common/buffer.h"
#include "common/span.h"
#include "vroom/plan.h"

namespace vroom
{

[[nodiscard]] Status compile_job_write(const CompileJob &job,
                                       common::Buffer &bytes,
                                       Diagnostics &diagnostics);

/* `job`'s strings and arrays go to `storage`.  Any bytes are safe to read:
   wrong ones are an error */
[[nodiscard]] Status compile_job_read(common::VspanRange<const uint8_t> bytes,
                                      Storage &storage, CompileJob &job,
                                      Diagnostics &diagnostics);

} // namespace vroom
#endif
