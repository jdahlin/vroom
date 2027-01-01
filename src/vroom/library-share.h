/*
 * library-share.h: the C++ sources of one command share vroom's C++ library:
 * its headers are analysed once.
 *
 * Purpose: a process analyses the headers that several of them include
 * (library-headers.h) and stops behind them (header-boundary.h).  It goes on as
 * one process for each source, which ends with the source's object and messages
 * written.
 * Boundary: the object and the messages are those of the source alone.
 * unit-watch.h tells when they would not be, which is an error.  No source is
 * compiled twice.
 */
#ifndef VCC_VROOM_LIBRARY_SHARE_H
#define VCC_VROOM_LIBRARY_SHARE_H

#include <optional>

#include "common/span.h"
#include "vroom/plan.h"
#include "vroom/scratch-file.h"
#include "vroom/session.h"
#include "vroom/storage.h"

namespace vroom
{

/* what became of a job */
struct SharedCompile {
    /* none: it did not share, and is to be compiled.  InternalError: its process
       ended without a word */
    std::optional<Status> status;
    ScratchFile messages; /* what the reporter wrote */
    /* the object, of a job that names no file for it */
    ScratchFile object;
};

/* `compiles`: one for each of `jobs`.  `is_told`: says which kind of source
   does not share (for who develops it).  For a process of one thread */
void library_share(common::VspanRange<const CompileJob> jobs,
                   const Reporter &reporter, bool is_told,
                   Kept<SharedCompile> &compiles);

} // namespace vroom
#endif
