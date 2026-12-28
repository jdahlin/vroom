/*
 * files.h: the only way the library reads a file.
 *
 * Purpose: a caller can give the content of any file (an unsaved header, an
 * object kept in memory), and what a job read is known exactly, because no
 * layer has another way to read.
 * Boundary: reading only; outputs are the session's to write.  Relative paths
 * are relative to the directory given here, never to the process's.  It knows
 * no include path: which names to try is its caller's.
 * Lifetime: one Files for one job or one lookup.  The bytes it gives are valid
 * as long as it is.
 * Threads: one at a time.
 */
#ifndef VCC_VROOM_FILES_H
#define VCC_VROOM_FILES_H

#include <optional>
#include <stdint.h>
#include <string_view>

#include "common/allocator.h"
#include "common/span.h"
#include "common/vector.h"
#include "vroom/diagnostic.h"
#include "vroom/storage.h"

namespace vroom
{

/* A file whose content the caller has.  It hides one of that name on disk */
struct GivenFile {
    std::string_view path;
    std::string_view content;
};

/* A file that was read.  The digest is of the bytes that were used, so a cache
   is right also when the file changed while the job ran */
struct FileRead {
    std::string_view path;
    uint64_t digest = 0; /* XXH3-64 */
};

/* The files a result depends on: with the job itself, all that a build system
   or a cache needs to know whether to run it again */
struct Dependencies {
    Storage storage;
    common::Owned<common::vector<FileRead>> read; /* in first use */
    /* paths that were looked for and had no file: one appearing there changes
       the result, which a depfile cannot say */
    common::Owned<common::vector<std::string_view>> absent;
};

class Files
{
  public:
    /* `given` must outlive this */
    Files(std::string_view directory, common::VspanRange<const GivenFile> given)
        : base(directory), given_files(given)
    {
    }

    /* the content; empty: there is no such file, which is no error and is
       remembered as absent.  A file that is there and cannot be read is
       Status::SystemFailed in `status`, with its reason */
    [[nodiscard]] std::optional<std::string_view>
    read(std::string_view path, Status &status, Diagnostics &diagnostics);

    const Dependencies &dependencies() const
    {
        return seen;
    }

  private:
    [[maybe_unused]] std::string_view base; /* (until the disk is read) */
    common::VspanRange<const GivenFile> given_files;
    Dependencies seen;
};

} // namespace vroom
#endif
