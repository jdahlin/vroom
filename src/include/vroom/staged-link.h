/*
 * staged-link.h: a link that starts before its last object is compiled.
 *
 * Purpose: a scheduler hands each object over when it is ready, in any order,
 * so that reading and resolving need not wait for the slowest compile
 * (doc/PLAN-build.md, "Compile-to-link pipelining").
 * Boundary: the output is that of Session::link with the same objects: their
 * place is the job's, never the order they came in.  It waits for nothing and
 * knows no compile; who has an object that failed gives the link up.
 * State: works, but saves no time yet: all the work is done in finish(), as the
 * linkers take all their inputs at once.
 * Lifetime: the session, the job and every object's bytes outlive finish().
 * Threads: one at a time.
 */
#ifndef VCC_VROOM_STAGED_LINK_H
#define VCC_VROOM_STAGED_LINK_H

#include <stdint.h>

#include "vroom/session.h"

namespace vroom
{

class StagedLink
{
  public:
    StagedLink(Session &with, const LinkJob &what);
    StagedLink(Session &with, LinkJob &&what) = delete; /* it must live on */
    StagedLink(StagedLink &&) = default;
    StagedLink &operator=(StagedLink &&) = default;

    /* The object that input number `input` of the job is: a CompiledInput's, or
       that of a File which another command makes and need not write.  Failed:
       that input is no object, or is here already */
    [[nodiscard]] Status object_add(uint32_t input, const ObjectInput &object,
                                    Diagnostics &diagnostics);

    /* After the last object.  A File that was not given is read from disk; a
       CompiledInput that was not is an error, and can still be added */
    [[nodiscard]] LinkResult finish(const StopFlag *stop = nullptr);

  private:
    Session *session;
    const LinkJob *job;
    common::Owned<common::vector<LinkObject>> objects; /* by input */
};

} // namespace vroom
#endif
