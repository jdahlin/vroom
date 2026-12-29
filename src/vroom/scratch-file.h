/*
 * scratch-file.h: a file that a layer writes text to, read back when it is
 * done.
 *
 * Purpose: layers that can only write to a file descriptor.
 * Boundary: gone with this object; nobody else has its name.
 */
#ifndef VCC_VROOM_SCRATCH_FILE_H
#define VCC_VROOM_SCRATCH_FILE_H

#include <array>
#include <stdint.h>

#include "common/allocator.h"
#include "common/span.h"
#include "common/vector.h"
#include "port/fd.h"
#include "port/file.h"

namespace vroom
{

class ScratchFile
{
  public:
    ScratchFile() = default;
    ScratchFile(const ScratchFile &) = delete;
    ScratchFile &operator=(const ScratchFile &) = delete;
    ~ScratchFile()
    {
        if (handle >= 0)
            port::file_temporary_close(handle, path.data());
    }
    bool open()
    {
        handle = port::file_temporary("vroom", path.data(), path.size());
        return handle >= 0;
    }
    bool is_open() const
    {
        return handle >= 0;
    }
    /* -1: it is not open */
    int descriptor() const
    {
        return handle;
    }
    /* for who opens it again */
    const char *name() const
    {
        return path.data();
    }
    /* false: errno says why */
    bool read(common::Owned<common::vector<uint8_t>> &to) const
    {
        port::MappedFile mapping;
        port::FileStat information{};
        if (!port::file_map_fd(handle, &mapping, &information))
            return false;
        to.append_range(common::VspanRange<const uint8_t>(
            mapping.p, mapping.p + mapping.n));
        return true;
    }

  private:
    int handle = -1;
    std::array<char, 4096> path{};
};

} // namespace vroom
#endif
