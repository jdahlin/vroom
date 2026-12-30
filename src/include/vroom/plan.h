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
#include <variant>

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

/* what one compile makes: an Action without the link */
enum class CompileAction : uint8_t {
    Preprocess,
    Dependencies,
    ModuleDependencies, /* OutputOptions::main is only named: the JSON is in
                           the result */
    Check,
    Assembly,
    Object
};

/* One source to one set of outputs */
struct CompileJob {
    JobPlace place;
    int64_t time = 0; /* Invocation::time */
    CompileAction action = CompileAction::Object;
    SourceInput source;
    Target target;
    PreprocessorOptions preprocessor;
    /* the toolchain's, behind the preprocessor's own directories */
    common::VspanRange<const IncludeDirectory> system_directories;
    CodegenOptions codegen;
    DiagnosticOptions diagnostics;
    InspectionOptions inspection;
};

/* The object of one of the plan's compiles.  Only the planner makes one: a
   command knows no compile */
struct CompiledInput {
    uint32_t compile = 0; /* the index in Plan::compiles */
};
using PlannedLinkInput = std::variant<LinkInput, CompiledInput>;

/* Inputs to one linked file.  `inputs` is complete: the linker adds no startup
   file, library or directory of its own */
struct LinkJob {
    JobPlace place;
    int64_t time = 0;
    Target target;
    LinkOptions options;
    common::VspanRange<const PlannedLinkInput> inputs;
    common::VspanRange<const std::string_view> system_library_directories;
    /* the toolchain's, for a link whose options name none */
    std::string_view dynamic_linker;
};

/* whose linkers read the archive */
enum class ArchiveFormat : uint8_t {
    Gnu,      /* also MinGW's and WebAssembly's */
    Darwin,   /* members at multiples of 8, as ld64 asks */
    Microsoft /* GNU's with a second symbol table, as lib.exe */
};

/* Files to one archive (vbuild's edges; no compiler command asks for one).
   A new archive each time: what was in the output before is gone */
struct ArchiveJob {
    JobPlace place;
    ArchiveFormat format = ArchiveFormat::Gnu;
    std::string_view output; /* empty: the result has the bytes */
    /* in their order; one that a compile left in memory is a given file */
    common::VspanRange<const std::string_view> members;
    /* names of the members in place of their bytes; Gnu alone has it */
    bool thin = false;
};

/* The jobs of one invocation.  Owns the lists of jobs and link inputs.  All
   else in a job is the invocation's and the toolchain's, which must outlive it:
   a PreparedCommand keeps the three together */
struct Plan {
    Storage storage;
    common::Owned<common::vector<CompileJob>> compiles;
    std::optional<LinkJob> link;
};

/* The jobs of a command and its toolchain.  Fails when the command asks for
   something contradictory (no input, one output for two files) or that its
   target has not (choices_unsupported) */
[[nodiscard]] Result<Plan> plan_make(const Invocation &invocation,
                                     const Toolchain &toolchain);

/* A command with its plan and all that the plan's jobs point to: the one thing
   to keep while a job may run.  A pointer to a job stays valid when it is
   moved.  Many are kept in a Kept (vroom/kept.h).  Made by Session::prepare;
   the toolchain is that session's, which must outlive it */
struct PreparedCommand {
    Invocation invocation;
    const Toolchain *toolchain = nullptr;
    Plan plan;
};

} // namespace vroom
#endif
