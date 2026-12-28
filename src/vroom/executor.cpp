/* executor.cpp: many jobs at once (vroom/executor.h).  A stub. */
#include "vroom/executor.h"

namespace vroom
{

Status Executor::submit(const CompileJob & /*job*/, CompileDone * /*done*/,
                        void * /*context*/, const StopFlag * /*stop*/,
                        Diagnostics &diagnostics)
{
    if (options.isolation == Isolation::WorkerProcesses)
        return unimplemented(diagnostics, "compiling in worker processes");
    return unimplemented(diagnostics, "compiling many units at once");
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a stub
bool Executor::wait_one()
{
    return false;
}

} // namespace vroom
