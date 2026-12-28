/*
 * prefix.h: headers analysed once for many units.
 *
 * Purpose: a group of compiles that begin with the same headers pays for them
 * once.
 * Boundary: an optimization that shows in nothing but time.  compile_with gives
 * what Session::compile would, or Status::PrefixMismatch and no output, and the
 * caller then compiles the unit alone.  Which units to group, and with which
 * headers, is the caller's to choose (vbuild).
 * Lifetime: a prefix belongs to its session, which must outlive it.  It is
 * read-only once open; units are compiled with it on any thread.
 * Open: how a unit works on top of a read-only analysis without a fork, which
 * today's implementation in vbuild needs and Windows has not.
 */
#ifndef VCC_VROOM_PREFIX_H
#define VCC_VROOM_PREFIX_H

#include "vroom/plan.h"
#include "vroom/result.h"

namespace vroom
{

class Session;

class Prefix
{
  public:
    explicit Prefix(Session &from) : session(&from)
    {
    }

    /* analyses the files `like` includes before its source, with its target,
       language and macros; its source and outputs are not looked at */
    [[nodiscard]] Status open(const CompileJob &like, Diagnostics &diagnostics);

    [[nodiscard]] CompileResult compile_with(const CompileJob &job) const;

    /* what it was made from: when one of these changed, open a new one */
    const Dependencies &dependencies() const
    {
        return seen;
    }

  private:
    Session *session;
    Dependencies seen;
};

} // namespace vroom
#endif
