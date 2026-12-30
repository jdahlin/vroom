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
#include <utility>

#include "common/allocator.h"
#include "common/span.h"
#include "common/vector.h"
#include "port/file.h"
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
    common::Owned<common::vector<FileRead>>
        read; /* in first use; a link's, by path */
    /* paths that were looked for and had no file: one appearing there changes
       the result, which a depfile cannot say */
    common::Owned<common::vector<std::string_view>> absent;
    /* paths of which only that they are there was asked */
    common::Owned<common::vector<std::string_view>> present;
    /* directories whose names were asked for; the digest is of the names */
    common::Owned<common::vector<FileRead>> listed;
};

/* Where files come from */
struct FileSource {
    std::string_view directory; /* what relative paths are relative to */
    common::VspanRange<const GivenFile> given;
    bool disk = true; /* false: there are only the given ones */
};

class Files
{
  public:
    /* what `from` points to must outlive this */
    explicit Files(const FileSource &from) : source(from)
    {
    }
    ~Files();
    Files(const Files &) = delete;
    Files &operator=(const Files &) = delete;

    /* the content; empty: there is no such file, which is no error and is
       remembered as absent.  A file that is there and cannot be read is
       Status::SystemFailed in `status`, with its reason */
    [[nodiscard]] std::optional<std::string_view>
    read(std::string_view path, Status &status, Diagnostics &diagnostics);

    /* whether there is such a file or directory; one that may not be looked at
       counts as absent.  A given file has the directories in its path */
    [[nodiscard]] bool exists(std::string_view path);

    /* the names in a directory, sorted; none if there is no such directory */
    [[nodiscard]] common::VspanRange<const std::string_view>
    names(std::string_view directory);

    /* what was asked so far */
    const Dependencies &dependencies() const
    {
        return seen;
    }
    /* the same, for a result that outlives this, which is then done */
    Dependencies dependencies_take()
    {
        return std::move(seen);
    }

  private:
    const char *disk_path(std::string_view path);

    FileSource source;
    Dependencies seen;
    common::Owned<common::vector<std::string_view>> contents; /* of seen.read */
    common::Owned<common::vector<port::FileMapping>> mapped;
    common::Owned<common::vector<char>> path_text; /* disk_path's */
};

} // namespace vroom
#endif
