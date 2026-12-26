/* Cases that need a process of their own, on a host without fork: one after another in this process. */
#include "check-internal.h"

namespace vtest_suite
{

void run_forked(Pool *pool, int)
{
    for (int slot = 0; slot < static_cast<int>(pool->picked.size()); slot++) {
        pool->verdicts[slot].why =
            pool->cases->judge(pool->cases->context, pool->picked[slot]);
        pool->verdicts[slot].judged = true;
        if (pool->first && pool->verdicts[slot].why &&
            verdict_is_failure(pool->verdicts[slot].why) &&
            pool_failure_reached(pool))
            break; /* -x: the later cases stay unjudged (NOT-RUN) */
    }
}

} // namespace vtest_suite
