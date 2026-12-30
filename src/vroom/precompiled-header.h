/*
 * precompiled-header.h: a header that stands for the start of a source.
 *
 * Purpose: clang's -emit-pch and -include-pch, as builds use them.  What is
 * kept is no analysed form but how to come to it: the macros and files that
 * were before the header, the header, and what has to be the same for them to
 * mean the same.  Who uses one reads the headers again, so a wrong or old one
 * can give an error and never another program.  To save the analysis is
 * prefix.h's.
 * Boundary: the file's form and whether it fits a job.  How a job begins with
 * its layers is compile-options.cpp's.  A file of clang's or v++'s is none.
 */
#ifndef VCC_VROOM_PRECOMPILED_HEADER_H
#define VCC_VROOM_PRECOMPILED_HEADER_H

#include "common/vector.h"
#include "vroom/files.h"
#include "vroom/plan.h"
#include "vroom/storage.h"

namespace vroom
{

/* a header, and what the command that precompiled it put before it */
struct HeaderLayer {
    common::VspanRange<const MacroAction> actions;
    std::string_view header; /* whole */
};
/* one, or more where a precompiled header was made with another */
using HeaderLayers = common::Owned<common::vector<HeaderLayer>>;

/* The layers of the file that `job` names, which are in `storage`.  Not Ok: it
   is none, does not fit the job, or a header has changed since */
[[nodiscard]] Status precompiled_header_read(const CompileJob &job,
                                             Files &files, Storage &storage,
                                             HeaderLayers &layers,
                                             Diagnostics &diagnostics);

/* what `actions` change, when the layers' are done: a macro that they leave as
   it is may have been undefined by a header, and stays so */
common::VspanRange<const MacroAction>
actions_after(const HeaderLayers &layers,
              common::VspanRange<const MacroAction> actions, Storage &storage);

/* the file for `job`, whose source is a header; `layers`: what it began with,
   `read`: every file that it read */
void precompiled_header_write(const CompileJob &job, const HeaderLayers &layers,
                              common::VspanRange<const FileRead> read,
                              Storage &storage,
                              common::Owned<common::vector<uint8_t>> &bytes);

} // namespace vroom
#endif
