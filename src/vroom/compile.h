/*
 * compile.h: one job carried out: a source through a front end, the code
 * generator and the assembler to its files.
 *
 * Purpose: the order of the stages, and the one place where a layer that gives
 * up (common/fail.h jumps) becomes a status.
 * Boundary: knows no session.  What the job asks for in each layer's words is
 * in compile-options.h; which jobs run, and when, is the caller's.
 * Threads: any number at a time; each has a workspace of its own.
 */
#ifndef VCC_VROOM_COMPILE_H
#define VCC_VROOM_COMPILE_H

#include "vroom/plan.h"
#include "vroom/result.h"
#include "vroom/stop.h"

namespace vroom
{

/* how, not what: none of these changes what the job makes */
struct CompileRun {
    const StopFlag *stop = nullptr;
    uint32_t threads = 0;         /* for the code generator; 0: one */
    bool replays_headers = false; /* SessionOptions::replays_headers */
    /* the process compiles nothing beside or after it: nobody will ask what
       the result depends on, and it does not say */
    bool is_last = false;
};

/* `shared_is_whole` becomes false when a bug of ours was met while something
   that other jobs use was locked: it may be half changed */
[[nodiscard]] CompileResult compile_run(const CompileJob &job,
                                        const CompileRun &how,
                                        bool &shared_is_whole);

} // namespace vroom
#endif
