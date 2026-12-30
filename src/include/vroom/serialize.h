/*
 * serialize.h: the keys of a job and of a toolchain.
 *
 * Purpose, each with its own function, since each needs other fields:
 *   compile_job_key    what the result follows from, for a cache
 *   prefix_key         what analysed headers follow from: jobs with equal
 *                      prefix keys can share them (the source and -g may differ)
 *   toolchain_key      what a found toolchain follows from: requests with
 *                      equal keys can share it
 *   job_write, job_read  the job itself, for a unit that the link compiles
 * Boundary: the job's fields and nothing else: no path is resolved and no file
 * looked at.  A cache compares the digests in Dependencies as well. 
 * No field can be forgotten: vroom/job-fields.h names every one with its class,
 * and does not compile when a struct has one more.
 */
#ifndef VCC_VROOM_SERIALIZE_H
#define VCC_VROOM_SERIALIZE_H

#include <stdint.h>
#include <string_view>

#include "common/buffer.h"
#include "vroom/plan.h"

namespace vroom
{

/* `build` names the compiler's own build: another one gives other output */
uint64_t compile_job_key(const CompileJob &job, std::string_view build);
uint64_t prefix_key(const CompileJob &job, std::string_view build);

/* what a found toolchain follows from, but for the files that are looked at */
uint64_t toolchain_key(const ToolchainRequest &request,
                       std::string_view directory);

/* All of `job`, for the same build to read */
void job_write(const CompileJob &job, common::Buffer &bytes);
/* ... into `job`, whose strings point into `bytes` and whose arrays are in
   `storage`; false: `bytes` is no job */
[[nodiscard]] bool job_read(std::string_view bytes, Storage &storage,
                            CompileJob &job);
/* What a function's code follows from besides its source: code may move
   between two units for which this is equal */
uint64_t codegen_key(const CompileJob &job);

} // namespace vroom
#endif
