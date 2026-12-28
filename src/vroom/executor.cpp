/* executor.cpp: many compiles at once (vroom/executor.h).  A stub. */
#include "vroom/executor.h"

namespace vroom
{

Status Executor::submit(uint64_t /*id*/, const CompileJob & /*job*/,
                        const StopFlag * /*stop*/, Diagnostics &diagnostics)
{
    if (options.isolation == Isolation::WorkerProcesses)
        return unimplemented(diagnostics, "compiling in worker processes");
    return unimplemented(diagnostics, "compiling many units at once");
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a stub
std::optional<Completion> Executor::wait_one()
{
    return std::nullopt;
}

} // namespace vroom
