/*
 * c-headers.h: the shared headers written in C's style that the front end
 * includes.  The front end is built with -Wold-style-cast
 * (doc/RESEARCH-cxx-style.md, rule 19); these headers are not its code, so
 * the warning is off while they are read.  The front end includes them only
 * through this file: a direct include fails the build.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_C_HEADERS_H
#define VCC_FRONTEND_CPLUSPLUS_C_HEADERS_H

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
#include "common/buffer.h"
#include "common/format.h"
#include "common/hash.h"
#include "common/region.h"
#include "common/softfloat.h"
#include "port/job-regions.h"
#include "port/stack-guard.h"

namespace cplusplus
{
/* job-regions.h's macros, which are C-style casts */
inline constexpr size_t job_region_keep = VJOB_REGION_KEEP;
inline constexpr size_t job_region_scratch = VJOB_REGION_SCRATCH;
} // namespace cplusplus
#pragma GCC diagnostic pop

#endif
