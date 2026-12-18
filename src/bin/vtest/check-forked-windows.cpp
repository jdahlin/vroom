/* Cases that need a process of their own, on a host without fork: one after another in this process. */
#include "check-internal.h"

namespace vtest_suite
{

void run_forked(Pool *pool, int)
{
    for (int slot = 0; slot < pool->picked.n; slot++) {
        pool->verdicts[slot].why =
            pool->cases->judge(pool->cases->context, pool->picked[slot]);
        pool->verdicts[slot].judged = true;
    }
}

} // namespace vtest_suite
