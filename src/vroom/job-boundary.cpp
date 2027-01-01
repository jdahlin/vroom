/* job-boundary.cpp: the end of a job that a layer gave up (job-boundary.h). */
#include "job-boundary.h"

#include <algorithm>
#include <setjmp.h>
#include <string.h>

#include "common/attributes.h"
#include "common/fail.h"
#include "diagnostic-collect.h"
#include "frontend/lex/lex.h"
#include "port/sync.h"

namespace vroom
{

void LastWords::take(void *context, const common::Message &message)
{
    auto &words = *static_cast<LastWords *>(context);
    const uint32_t at = words.count.fetch_add(1);
    if (at >= words.all.size())
        return;
    Words &one = words.all[at];
    one.level = message.level;
    one.id = message.id;
    one.length = std::min(message.text.size(), one.text.size());
    memcpy(one.text.data(), message.text.data(), one.length);
}

void LastWords::give(Diagnostics &diagnostics) const
{
    const uint32_t kept =
        std::min(count.load(), static_cast<uint32_t>(all.size()));
    for (uint32_t i = 0; i < kept; i++)
        diagnostics.add({.severity = severity_of(all[i].level),
                         .id = all[i].id,
                         .message = {all[i].text.data(), all[i].length}});
}

/* What is asked of the thread's own variables after the work: not in place, for
   the address would be kept over it, and the work may end in another process
   (port/stack-switch.h) */
VNOINLINE static bool bug_was_met()
{
    return common::job_internal_error;
}
VNOINLINE static int locks_held()
{
    return port::mutexes_held();
}
VNOINLINE static void locks_release(int held)
{
    port::mutexes_release(held);
}

/* (no object with a destructor may live here: a jump runs none) */
JobEnd job_guarded(void (*work)(void *), void *context, const char *name,
                   const LastWords &words)
{
    jmp_buf exit;
    const common::JobContext before = common::job_context_get();
    const int held = locks_held();
    if (setjmp(exit)) {
        const bool is_bug =
            common::job_failure_status() == common::internal_error_status;
        const bool held_lock = locks_held() > held;
        locks_release(held);
        lex::file_load_abandon();
        common::job_context_set(before);
        return {.how = is_bug ? Ended::ByBug : Ended::ByFailure,
                .held_lock = held_lock};
    }
    common::job_context_set({.exit = &exit,
                             .name = name,
                             .fail_echoes = false,
                             .messages = &words.sink()});
    work(context);
    common::job_context_set(before);
    /* (a part that ran on another thread, or was tried) */
    if (bug_was_met()) {
        common::job_failure_status();
        return {.how = Ended::ByBug};
    }
    return {};
}

} // namespace vroom
