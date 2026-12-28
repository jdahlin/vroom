/*
 * session.h: vroom as a library: compile, link and archive.
 *
 * Purpose: holds what jobs share, so that the second job is cheaper than the
 * first: found toolchains, files read, memory to use again.  A compiler command
 * makes one session and ends; vbuild keeps one for a build.
 * Boundary: services only.  Nothing in a session changes a job's result: what
 * does is in the job, or results could not be cached or repeated.  A session
 * reads no command line and no environment variable, prints nothing, and is not
 * passed down: each layer below gets the one service it needs.
 * Threads: compile, link and archive may be called from any thread, many at a
 * time.  All draw on port/task.h's one budget of CPU threads.
 * Errors: a wrong input or a bug of ours that is caught is a status.  A real
 * crash ends the process: who must survive one uses an Executor.
 */
#ifndef VCC_VROOM_SESSION_H
#define VCC_VROOM_SESSION_H

#include "vroom/plan.h"
#include "vroom/result.h"

namespace vroom
{

/* Aids for vroom's own developers, in place of the VCC_* environment
   variables.  May make a job slower or print; never makes a different output */
struct DeveloperOptions {
    bool verify = false; /* check the IR after every pass */
    bool time = false;
};

struct SessionOptions {
    /* CPU threads for all jobs together; 0: the machine's */
    int threads = 0;
    /* what relative paths are relative to; empty: the process's directory */
    std::string_view directory;
    DeveloperOptions developer;
};

/* Called with each job's result as it is ready, one call at a time, on the
   thread that called Session::run.  The records are gone when it returns */
struct Reporter {
    void *context = nullptr;
    /* from finding the toolchain and planning */
    void (*prepared)(void *context, const Diagnostics &diagnostics) = nullptr;
    void (*compiled)(void *context, const CompileJob &job,
                     const CompileResult &result) = nullptr;
    void (*linked)(void *context, const LinkJob &job,
                   const LinkResult &result) = nullptr;
};

class Session
{
  public:
    explicit Session(const SessionOptions &given) : options(given)
    {
    }
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    /* a whole command: finds its toolchain, plans, runs the jobs.  For a front
       end with nothing of its own to schedule.  The first status not Ok */
    [[nodiscard]] Status run(const Invocation &invocation,
                             const Reporter &reporter);

    /* the single jobs, for who has a scheduler (vbuild) */
    [[nodiscard]] CompileResult compile(const CompileJob &job);
    /* `compiles`: the results of the plan's compiles, by index, for the inputs
       that are LinkInputKind::Compiled */
    [[nodiscard]] LinkResult
    link(const LinkJob &job, common::VspanRange<const CompileResult> compiles);
    [[nodiscard]] ArchiveResult archive(const ArchiveJob &job);

  private:
    SessionOptions options;
};

} // namespace vroom
#endif
