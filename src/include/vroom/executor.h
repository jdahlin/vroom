/*
 * executor.h: many jobs at once, in this process or in worker processes.
 *
 * Purpose: lets vbuild choose between the two without knowing the difference:
 *   SameProcess      one session shared by all jobs: the least memory and the
 *                    most reuse, but a crash in one job ends the build
 *   WorkerProcesses  each long-lived worker has a session of its own: a crash
 *                    costs that job and its worker's warm state, no more
 * Boundary: runs what it is given, in the order given as threads allow.  It
 * knows no graph, priority or dirtiness: which job is next is the caller's.
 * A job's output is the same in both ways.  A session that is no longer usable
 * is replaced.
 * Threads: one thread submits and waits; completions are called on it.
 */
#ifndef VCC_VROOM_EXECUTOR_H
#define VCC_VROOM_EXECUTOR_H

#include <stdint.h>

#include "vroom/plan.h"
#include "vroom/result.h"
#include "vroom/session.h"

namespace vroom
{

enum class Isolation : uint8_t { SameProcess, WorkerProcesses };

struct ExecutorOptions {
    Isolation isolation = Isolation::SameProcess;
    SessionOptions session; /* threads: the jobs at once, over all workers */
};

/* called from wait_one with a job's result, which it may take */
using CompileDone = void(void *context, CompileResult &&result);

class Executor
{
  public:
    explicit Executor(const ExecutorOptions &given) : options(given)
    {
    }
    /* what still runs is stopped and waited for; no `done` is called for it */
    ~Executor() = default;
    Executor(const Executor &) = delete;
    Executor &operator=(const Executor &) = delete;

    /* queues the job, which must live until `done` was called.  Not Ok: it was
       not queued, and `done` is not called */
    [[nodiscard]] Status submit(const CompileJob &job, CompileDone *done,
                                void *context, const StopFlag *stop,
                                Diagnostics &diagnostics);

    /* waits for one job to end and calls its `done`; false: none is left */
    bool wait_one();

  private:
    ExecutorOptions options;
};

} // namespace vroom
#endif
