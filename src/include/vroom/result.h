/*
 * result.h: what a job gives back.
 *
 * Purpose: everything a caller may act on after a job, without reading what
 * the job printed or parsing the depfile it wrote.
 * Boundary: facts of one job.  What to do about them (print, retry, rebuild) is
 * the caller's.  A result owns all it holds and refers to no job or session.
 */
#ifndef VCC_VROOM_RESULT_H
#define VCC_VROOM_RESULT_H

#include <optional>
#include <stdint.h>
#include <string_view>

#include "common/allocator.h"
#include "common/span.h"
#include "common/vector.h"
#include "vroom/diagnostic.h"
#include "vroom/files.h"
#include "vroom/scratch-file.h"

namespace vroom
{

/* An object as a linker takes it: bytes, whoever has them (a compile's result, a
   cache, a mapped file, a worker's memory).  Owns nothing */
struct ObjectInput {
    std::string_view name; /* for messages and debug information */
    common::VspanRange<const uint8_t> contents;
};

/* empty: the caller has none */
using LinkObject = std::optional<ObjectInput>;

struct CompileResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    Dependencies dependencies;
    /* the job's time is in the output: a cache must not keep it */
    bool time_used = false;
    /* the main output's bytes, when the job named no file for it; of a
       Preprocess that failed, the text there is all the same (as clang) */
    common::Owned<common::vector<uint8_t>> output;
    /* of a Rust crate that is compiled for others: what its procedural macros
       said, which its archive has beside the object, whatever that is */
    common::Owned<common::vector<uint8_t>> macro_answers;
    /* what InspectionOptions asked to see beside the output: dumps, reports */
    ScratchFile listing;
};

struct LinkResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    /* files alone, by path: not the objects that compiles of this process made */
    Dependencies dependencies;
    /* what LinkOptions::garbage_listed asked for */
    ScratchFile listing;
};

struct ArchiveResult {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    Dependencies dependencies;
    /* the archive, when the job named no file for it */
    common::Owned<common::vector<uint8_t>> output;
};

} // namespace vroom
#endif
