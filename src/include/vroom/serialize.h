/*
 * serialize.h: a job as bytes, and its keys.
 *
 * Purpose, each with its own function, since each needs other fields:
 *   compile_job_write  all of a job, to send it to a worker process
 *   compile_job_key    what the result follows from, for a cache
 *   prefix_key         what analysed headers follow from: jobs with equal
 *                      prefix keys can share them (the source and -g may differ)
 *   toolchain_key      what a found toolchain follows from: requests with
 *                      equal keys can share it
 * Boundary: the job's fields and nothing else: no path is resolved and no file
 * looked at.  A cache compares the digests in Dependencies as well.  The bytes
 * are for the same build of vroom; there is no compatibility between versions.
 * No field can be forgotten: vroom/job-fields.h names every one with its class,
 * and does not compile when a struct has one more.
 */
#ifndef VCC_VROOM_SERIALIZE_H
#define VCC_VROOM_SERIALIZE_H

#include <stdint.h>
#include <string_view>

#include "common/buffer.h"
#include "common/span.h"
#include "vroom/plan.h"

namespace vroom
{

void compile_job_write(const CompileJob &job, common::Buffer &bytes);

/* `job`'s strings and arrays go to `storage`.  Any bytes are safe to read:
   wrong ones are an error */
[[nodiscard]] Status compile_job_read(common::VspanRange<const uint8_t> bytes,
                                      Storage &storage, CompileJob &job,
                                      Diagnostics &diagnostics);

/* `build` names the compiler's own build: another one gives other output */
uint64_t compile_job_key(const CompileJob &job, std::string_view build);
uint64_t prefix_key(const CompileJob &job, std::string_view build);

/* what a found toolchain follows from, but for the files that are looked at */
uint64_t toolchain_key(const ToolchainRequest &request,
                       std::string_view directory);

} // namespace vroom
#endif
