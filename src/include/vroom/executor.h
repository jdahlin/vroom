/*
 * executor.h: many compiles at once, in this process or in worker processes.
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
 * Compiles only: they are what crashes and what there are many of.  Links and
 * archives are the session's.
 * State: SameProcess is written, WorkerProcesses a stub.
 * Threads: one thread submits and waits.  Jobs run on port/task.h's pool, as
 * many at once as its budget has.
 */
#ifndef VCC_VROOM_EXECUTOR_H
#define VCC_VROOM_EXECUTOR_H

#include <optional>
#include <stdint.h>

#include "port/sync.h"
#include "vroom/plan.h"
#include "vroom/result.h"
#include "vroom/session.h"

namespace vroom
{

enum class Isolation : uint8_t { SameProcess, WorkerProcesses };

struct ExecutorOptions {
    Isolation isolation = Isolation::SameProcess;
    SessionOptions session; /* of each worker, or the only one */
};

/* a job that ended: `id` is what it was submitted with */
struct Completion {
    uint64_t id = 0;
    CompileResult result;
};

class Executor
{
  public:
    explicit Executor(const ExecutorOptions &given);
    /* What has not begun does not, and what runs is waited for.  To end that
       sooner, request the jobs' own StopFlag first */
    ~Executor();
    Executor(const Executor &) = delete;
    Executor &operator=(const Executor &) = delete;

    /* Queues the job.  `id` is the caller's name for it, and may be used again
       when it was completed.  The job, with all it points to (keep its
       PreparedCommand), and `stop` must live until then.  Not Ok: it was not
       queued, and is never completed */
    [[nodiscard]] Status submit(uint64_t id, const CompileJob &job,
                                const StopFlag *stop, Diagnostics &diagnostics);
    Status submit(uint64_t id, CompileJob &&job, const StopFlag *stop,
                  Diagnostics &diagnostics) = delete;

    /* waits for one job to end, whichever is first; empty: none is left */
    [[nodiscard]] std::optional<Completion> wait_one();

  private:
    struct Work;
    static void work_run(void *work);

    ExecutorOptions options;
    Session session;
    port::Mutex mutex = PORT_MUTEX_INIT; /* of what follows */
    port::Cond ended = PORT_COND_INIT;
    Work *first_done = nullptr, *last_done = nullptr; /* in their order */
    uint32_t running = 0;                             /* queued ones too */
    bool closing = false;
};

} // namespace vroom
#endif
