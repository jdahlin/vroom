/*
 * scratch-file.h: a file that a layer writes text to, mapped or read when
 * it is done.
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
    ScratchFile(ScratchFile &&other) noexcept
    {
        take(other);
    }
    ScratchFile &operator=(ScratchFile &&other) noexcept
    {
        if (this != &other) {
            close();
            take(other);
        }
        return *this;
    }
    ~ScratchFile()
    {
        close();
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
    /* what has been written, for data() and size(): not copied, a listing can
       have gigabytes; false: errno says why */
    bool map()
    {
        unmap();
        port::FileStat information{};
        return port::file_map_fd(handle, &mapping, &information);
    }
    /* false: errno says why */
    bool read(common::Owned<common::vector<uint8_t>> &to)
    {
        if (!map())
            return false;
        to.append_range(
            common::VspanRange<const uint8_t>(data(), data() + size()));
        return true;
    }
    /* empty before map() */
    const uint8_t *data() const
    {
        return mapping.p;
    }
    size_t size() const
    {
        return mapping.n;
    }

  private:
    void unmap()
    {
        port::file_unmap(&mapping);
        mapping = {.p = nullptr, .n = 0};
    }
    /* (Windows deletes no file that is mapped) */
    void close()
    {
        unmap();
        if (handle >= 0)
            port::file_temporary_close(handle, path.data());
        handle = -1;
    }
    void take(ScratchFile &other)
    {
        handle = other.handle;
        path = other.path;
        mapping = other.mapping;
        other.handle = -1;
        other.mapping = {.p = nullptr, .n = 0};
    }

    int handle = -1;
    std::array<char, 4096> path{};
    port::FileMapping mapping{.p = nullptr, .n = 0};
};

} // namespace vroom
#endif
