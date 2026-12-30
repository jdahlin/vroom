/*
 * debug-bundle.h: OUT.dSYM, the debug information of a macOS program.
 *
 * Purpose: a Mach-O program has no debug information of its own.  It names the
 * objects that do, and those of a command that also links are gone when it
 * ends: as in clang's driver, dsymutil collects what they have before that.
 * Boundary: the one place where v++ starts another program.  It changes where
 * the plan's objects are, for the time of the command, and nothing else.
 */
#ifndef VCC_BIN_VXX_DEBUG_BUNDLE_H
#define VCC_BIN_VXX_DEBUG_BUNDLE_H

#include "vroom/diagnostic.h"
#include "vroom/plan.h"

namespace vxx
{

class DebugBundle
{
  public:
    DebugBundle() = default;
    DebugBundle(const DebugBundle &) = delete;
    DebugBundle &operator=(const DebugBundle &) = delete;
    /* the objects go */
    ~DebugBundle();

    /* Before the plan runs: its objects are files beside the output, when
       their debug information is wanted.  Else it does nothing */
    void objects_place(vroom::Plan &plan, vroom::Diagnostics &diagnostics);

    /* After the link.  What dsymutil says goes to `stream`.  Without dsymutil
       the program is as good, so that is a warning */
    void collect(const vroom::Plan &plan, int stream,
                 vroom::Diagnostics &diagnostics);

  private:
    vroom::Storage storage;
    std::string_view directory; /* empty: no bundle is wanted */
};

} // namespace vxx
#endif
