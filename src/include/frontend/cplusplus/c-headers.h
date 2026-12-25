/*
 * c-headers.h: the shared headers written in C's style that the front end
 * includes.  The front end is built with -Wold-style-cast; these headers are not its code, so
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
#include "port/stable-memory.h"
#include "port/stack-guard.h"
#pragma GCC diagnostic pop

#endif
