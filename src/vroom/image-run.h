/*
 * image-run.h: a compile by an image of the library (vroom/header-image.h).
 *
 * Purpose: finds or makes the image of a job, and goes on from it.
 * Boundary: what stops and goes on is compile.cpp's (header-boundary.h), what a
 * file of memory is port/'s, and the rules are unit-watch.cpp's.
 */
#ifndef VCC_VROOM_IMAGE_RUN_H
#define VCC_VROOM_IMAGE_RUN_H

#include "compile.h"

namespace vroom
{

/* false: the job has none, and nothing has happened; else `result` is the job's.
   For the one compile of a process (CompileRun::is_last) */
[[nodiscard]] bool image_compile(const CompileJob &job, const CompileRun &how,
                                 CompileResult &result);

/* the job was compiled without one, by HeaderImage::again: the next time it is
   not tried (a job that failed is, once it is mended) */
void image_missed_keep(const HeaderImage &image);

} // namespace vroom
#endif
