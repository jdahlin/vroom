/*
 * output-files.h: a job's files, which appear together or not at all.
 *
 * Purpose: a job that fails or is killed leaves the old files or none, never
 * half of one or an object without its depfile's news.
 * Boundary: writes what it is given.  Renaming is one call per file, so a
 * process that ends between two leaves the first new and the second old.
 */
#ifndef VCC_VROOM_OUTPUT_FILES_H
#define VCC_VROOM_OUTPUT_FILES_H

#include <stdint.h>
#include <string_view>

#include "common/span.h"
#include "vroom/diagnostic.h"

namespace vroom
{

struct OutputFile {
    std::string_view path; /* relative to the directory given with it */
    common::VspanRange<const uint8_t> contents;
};

/* Each is written beside its place, then all are renamed.  What is no regular
   file (/dev/null, a pipe) is written where it is.  Not Ok: SystemFailed */
[[nodiscard]] Status
output_files_write(std::string_view directory,
                   common::VspanRange<const OutputFile> files,
                   Diagnostics &diagnostics);

} // namespace vroom
#endif
