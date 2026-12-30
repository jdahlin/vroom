/*
 * stop.h: asking work that runs to end early.
 *
 * Purpose: vbuild stops its jobs on Ctrl-C or after the first failure.
 * Boundary: a request, not a command: a job looks at the flag between pieces of
 * work, leaves no output file and answers Status::Cancelled.  The flag is an
 * argument of a call and never part of a job, whose result it does not change.
 * Threads: any thread, and a signal handler, may ask.
 */
#ifndef VCC_VROOM_STOP_H
#define VCC_VROOM_STOP_H

#include <atomic>

namespace vroom
{

class StopFlag
{
  public:
    void request()
    {
        flag.store(true, std::memory_order_relaxed);
    }
    bool requested() const
    {
        return flag.load(std::memory_order_relaxed);
    }

  private:
    std::atomic<bool> flag = false;
};

/* null: the call cannot be stopped */
inline bool stop_requested(const StopFlag *stop)
{
    return stop && stop->requested();
}

} // namespace vroom
#endif
