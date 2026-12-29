/*
 * job-boundary.h: where a layer that cannot go on lands.
 *
 * Purpose: the layers end a job by a jump (common/fail.h), which runs no
 * destructor.  This is the one place that makes a status of it, and keeps what
 * they said.
 * Boundary: knows no layer.  What `work` has to give back is its caller's,
 * outside of the call.
 */
#ifndef VCC_VROOM_JOB_BOUNDARY_H
#define VCC_VROOM_JOB_BOUNDARY_H

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "common/message.h"
#include "vroom/diagnostic.h"

namespace vroom
{

/* ByFailure: a limit, or no memory */
enum class Ended : uint8_t { ByReturn, ByFailure, ByBug };

/* What the layers said when they gave up, which may be for want of memory: kept
   without any.  A second thread of the job can fail too; what does not fit is
   lost */
class LastWords
{
  public:
    LastWords() = default;
    LastWords(const LastWords &) = delete;
    LastWords &operator=(const LastWords &) = delete;

    const common::MessageSink &sink() const
    {
        return taker;
    }
    /* once the job is over */
    void give(Diagnostics &diagnostics) const;

  private:
    struct Words {
        common::MessageLevel level = common::MessageLevel::Error;
        std::string_view id; /* a literal */
        size_t length = 0;
        std::array<char, 1100> text{};
    };
    static void take(void *context, const common::Message &message);

    common::MessageSink taker = {.context = this, .take = take};
    std::atomic<uint32_t> count = 0;
    std::array<Words, 4> all;
};

struct JobEnd {
    Ended how = Ended::ByReturn;
    /* a jump left a lock of the process behind (it is released): what that
       lock guards may be in any state */
    bool held_lock = false;
};

/* work(context), with a place to jump to.  `name`: the job, in `words` */
[[nodiscard]] JobEnd job_guarded(void (*work)(void *), void *context,
                                 const char *name, const LastWords &words);

} // namespace vroom
#endif
