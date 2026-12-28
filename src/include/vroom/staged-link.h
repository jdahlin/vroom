/*
 * staged-link.h: a link that starts before its last object is compiled.
 *
 * Purpose: a scheduler hands each object over when it is ready, in any order,
 * so that reading and resolving need not wait for the slowest compile
 * (doc/PLAN-build.md, "Compile-to-link pipelining").
 * Boundary: the output is that of Session::link with the same objects: their
 * place is the job's, never the order they came in.  It waits for nothing and
 * knows no compile; who has an object that failed gives the link up.
 * State: the interface and its checks are written; all the work is still done
 * in finish().
 * Lifetime: the session, the job and every object's bytes outlive finish().
 * Threads: one at a time.
 */
#ifndef VCC_VROOM_STAGED_LINK_H
#define VCC_VROOM_STAGED_LINK_H

#include <optional>
#include <stdint.h>

#include "vroom/session.h"

namespace vroom
{

class StagedLink
{
  public:
    StagedLink(Session &with, const LinkJob &what);
    StagedLink(Session &with, LinkJob &&what) = delete; /* it must live on */
    StagedLink(const StagedLink &) = delete;
    StagedLink &operator=(const StagedLink &) = delete;

    /* the object of the plan's compile `compile`.  Failed: the link takes none
       of that number, or has it already */
    [[nodiscard]] Status object_add(uint32_t compile, const ObjectInput &object,
                                    Diagnostics &diagnostics);

    /* after the last object; an object that is missing is an error,
       and can still be added */
    [[nodiscard]] LinkResult finish(const StopFlag *stop = nullptr);

  private:
    Session *session;
    const LinkJob *job;
    /* by the number of the compile; empty: not here, or not of this link */
    common::Owned<common::vector<std::optional<ObjectInput>>> objects;
};

} // namespace vroom
#endif
