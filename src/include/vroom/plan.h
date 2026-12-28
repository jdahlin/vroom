/*
 * plan.h: an invocation cut into jobs that can run.
 *
 * Purpose: the unit of scheduling.  A job says everything its work depends on,
 * so it can run on any thread, in another process, or not at all when a cache
 * has its result.
 * Boundary: planning decides and does nothing: it opens no file, creates no
 * temporary and starts no job.  A plan has no order but the one its data gives:
 * the link needs its compiles, the compiles need nothing of each other.
 */
#ifndef VCC_VROOM_PLAN_H
#define VCC_VROOM_PLAN_H

#include <optional>
#include <stdint.h>
#include <string_view>

#include "common/span.h"
#include "common/vector.h"
#include "vroom/inspection.h"
#include "vroom/diagnostic.h"
#include "vroom/invocation.h"
#include "vroom/options.h"
#include "vroom/storage.h"
#include "vroom/toolchain.h"

namespace vroom
{

/* Where a job works: in every job, since it decides what a path means */
struct JobPlace {
    std::string_view directory; /* Invocation::directory */
    common::VspanRange<const GivenFile> given_files;
};

/* One source to one set of outputs.  Never has Action::Link */
struct CompileJob {
    JobPlace place;
    int64_t time = 0; /* Invocation::time */
    Action action = Action::Object;
    SourceInput source;
    Target target;
    PreprocessorOptions preprocessor;
    /* the toolchain's, behind the preprocessor's own directories */
    common::VspanRange<const IncludeDirectory> system_directories;
    CodegenOptions codegen;
    DiagnosticOptions diagnostics;
    InspectionOptions inspection;
};

/* Inputs to one linked file.  `inputs` is complete: the linker adds no startup
   file, library or directory of its own */
struct LinkJob {
    JobPlace place;
    int64_t time = 0;
    Target target;
    LinkOptions options;
    common::VspanRange<const LinkInput> inputs;
    common::VspanRange<const std::string_view> system_library_directories;
    /* the toolchain's, for a link whose options name none */
    std::string_view dynamic_linker;
};

/* Files to one archive (vbuild's edges; no compiler command asks for one) */
struct ArchiveJob {
    JobPlace place;
    std::string_view output;
    common::VspanRange<const std::string_view> members;
    bool thin = false; /* names of the members in place of their bytes */
};

/* The jobs of one invocation.  Owns its arrays; the strings are the
   invocation's and the toolchain's, which must outlive it */
struct Plan {
    Storage storage;
    common::Owned<common::vector<CompileJob>> compiles;
    std::optional<LinkJob> link;
};

/* `plan` made from a command and its toolchain.  Fails when the command asks
   for something contradictory (no input, one output for two sources) */
[[nodiscard]] Status plan_make(const Invocation &invocation,
                               const Toolchain &toolchain, Plan &plan,
                               Diagnostics &diagnostics);

} // namespace vroom
#endif
