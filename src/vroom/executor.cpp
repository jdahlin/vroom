/* executor.cpp: many compiles at once (vroom/executor.h). */
#include "vroom/executor.h"

#include <utility>

#include "port/task.h"
#include "vroom/kept.h"

namespace vroom
{

struct Executor::Work {
    Executor *owner = nullptr;
    const CompileJob *job = nullptr;
    const StopFlag *stop = nullptr;
    Completion completion;
    Work *next = nullptr; /* in the list of those that ended */
};

Executor::Executor(const ExecutorOptions &given)
    : options(given), session(given.session)
{
}

Executor::~Executor()
{
    {
        const port::Lock lock(mutex);
        closing = true;
        while (running)
            port::cond_wait(&ended, &mutex);
    }
    while (first_done) {
        Work *work = first_done;
        first_done = work->next;
        value_release(work);
    }
    port::cond_destroy(&ended);
    port::mutex_destroy(&mutex);
}

/* one job, on a thread of the pool */
void Executor::work_run(void *work_pointer)
{
    auto *work = static_cast<Work *>(work_pointer);
    Executor &owner = *work->owner;
    bool skipped = false;
    {
        const port::Lock lock(owner.mutex);
        skipped = owner.closing;
    }
    if (!skipped)
        work->completion.result = owner.session.compile(*work->job, work->stop);

    const port::Lock lock(owner.mutex);
    if (owner.last_done)
        owner.last_done->next = work;
    else
        owner.first_done = work;
    owner.last_done = work;
    owner.running--;
    /* (under the lock: with the last one the executor may go) */
    port::cond_signal(&owner.ended);
}

Status Executor::submit(uint64_t id, const CompileJob &job,
                        const StopFlag *stop, Diagnostics &diagnostics)
{
    if (options.isolation == Isolation::WorkerProcesses)
        return unimplemented(diagnostics, "compiling in worker processes");
    Work *work = value_make<Work>(Work{.owner = this,
                                       .job = &job,
                                       .stop = stop,
                                       .completion = {.id = id, .result = {}}});
    {
        const port::Lock lock(mutex);
        running++;
    }
    port::task_spawn(work_run, work);
    return Status::Ok;
}

std::optional<Completion> Executor::wait_one()
{
    Work *work = nullptr;
    port::task_blocking_begin();
    {
        const port::Lock lock(mutex);
        while (!first_done && running)
            port::cond_wait(&ended, &mutex);
        work = first_done;
        if (work) {
            first_done = work->next;
            if (!first_done)
                last_done = nullptr;
        }
    }
    port::task_blocking_end();
    if (!work)
        return std::nullopt;
    std::optional<Completion> completion = std::move(work->completion);
    value_release(work);
    return completion;
}

} // namespace vroom
