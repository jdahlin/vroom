/*
 * Files, over the host (port/fd.h): the one place the tools map, read and write whole files.
 *
 *   file_map(abs, &m, &st)          a whole file mapped read-only (an empty file maps
 *                                    to p = NULL, n = 0); false with errno set on any
 *                                    failure (open, stat, map).  Also filled: st
 *   vfile_map_at(dirfd, path, &m)    the same relative to a directory (CURRENT_DIR for the
 *                                    process's); no stat result
 *   vfile_map_fd(fd, &m, &st)        the same for a file the caller opened (it closes fd)
 *   vfile_unmap(&m)                  and port::MappedFile, which does it at the end of a block
 *   file_read(dir, path, &n)        the whole file in malloc'ed memory with a NUL after
 *                                    its n bytes (free() it), or NULL with errno set
 *   vfile_write_all(fd, p, n)        write all n bytes, continuing after a short write and
 *                                    retrying on EINTR; false with errno set on an error
 *   vpath_join(dir, path, out, cap)  `path` as is when it is absolute, else dir/path (no
 *                                    doubled slash); false when it does not fit in cap bytes
 *
 * None of them fails the job: the caller decides what an error means.
 */
#ifndef VCC_PORT_FILE_H
#define VCC_PORT_FILE_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/scoped-cleanup.h"
#include "port/fd.h"
#include "port/path.h"
#include "port/reserve.h"

namespace port
{

struct FileMapping {
    const unsigned char *p;
    size_t n;
};

/* map an open file (st is its stat): as file_map, for a caller that opens the file itself */
inline bool file_map_fd(int fd, port::FileMapping *m, port::FileStat *st)
{
    const void *p = nullptr;

    m->p = nullptr;
    m->n = 0;
    if (port::file_stat(fd, st))
        return false;
    if (st->st_size) {
        if (!port::file_map_read(fd, static_cast<size_t>(st->st_size), &p))
            return false;
        m->p = static_cast<const unsigned char *>(p);
        m->n = static_cast<size_t>(st->st_size);
    }
    return true;
}

inline VUSE VNONNULL_ALL bool file_map(const char *abs, port::FileMapping *m,
                                       port::FileStat *st)
{
    int fd = port::file_open_read(abs);
    bool ok = false;
    int saved = 0;

    m->p = nullptr;
    m->n = 0;
    if (fd < 0)
        return false;
    ok = port::file_map_fd(fd, m, st);
    saved = errno;
    port::file_close(fd);
    errno = saved;
    return ok;
}

inline VUSE VNONNULL_ALL bool file_map_at(port::Dir dir, const char *path,
                                          port::FileMapping *m)
{
    port::FileStat st{};
    int fd = port::file_open_read_at(dir, path);
    bool ok = false;
    int saved = 0;

    m->p = nullptr;
    m->n = 0;
    if (fd < 0)
        return false;
    ok = port::file_map_fd(fd, m, &st);
    saved = errno;
    port::file_close(fd);
    errno = saved;
    return ok;
}

inline VNONNULL_ALL void file_unmap(port::FileMapping *m)
{
    if (m->p)
        port::file_unmap_read(m->p, m->n);
}

/* a mapping that is unmapped at the end of its block */
struct MappedFile : FileMapping {
    MappedFile() : FileMapping{.p = nullptr, .n = 0}
    {
    }
    MappedFile(const MappedFile &) = delete;
    MappedFile &operator=(const MappedFile &) = delete;
    ~MappedFile()
    {
        file_unmap(this);
    }
};

inline VUSE VNONNULL_ALL void *file_read(port::Dir dir, const char *path,
                                         size_t *n)
{
    int fd = port::file_open_read_at(dir, path);
    port::FileStat st{};
    char *data = nullptr;
    size_t got = 0;

    *n = 0;
    if (fd < 0)
        return nullptr;
    if (port::file_stat(fd, &st)) {
        int saved = errno;

        port::file_close(fd);
        errno = saved;
        return nullptr;
    }
    data = static_cast<char *>(malloc(static_cast<size_t>(st.st_size) + 1));
    if (!data) {
        port::file_close(fd);
        errno = ENOMEM;
        return nullptr;
    }
    while (got < static_cast<size_t>(st.st_size)) {
        intptr_t r = port::file_read_bytes(
            fd, data + got, static_cast<size_t>(st.st_size) - got);

        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0) {
            int saved = errno;

            free(data);
            port::file_close(fd);
            errno = saved;
            return nullptr;
        }
        if (r == 0)
            break; /* (a file that shrank: the bytes there were) */
        got += static_cast<size_t>(r);
    }
    port::file_close(fd);
    data[got] = 0;
    *n = got;
    return data;
}

inline VNONNULL(2) bool file_write_all(int fd, const void *p, size_t n)
{
    const char *c = static_cast<const char *>(p);

    port::vaddress_touch(p, n);
    while (n) {
        intptr_t w = port::file_write_bytes(fd, c, n);

        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0) {
            if (w == 0)
                errno = EIO;
            return false;
        }
        c += w;
        n -= static_cast<size_t>(w);
    }
    return true;
}

inline VNONNULL_ALL bool vpath_join(const char *dir, const char *path,
                                    char *out, size_t cap)
{
    size_t dn = strlen(dir), pn = strlen(path);

    if (port::path_is_separator(path[0]) || port::path_is_absolute(path) ||
        !dn) {
        if (pn + 1 > cap)
            return false;
        memcpy(out, path, pn + 1);
        return true;
    }
    if (port::path_is_separator(dir[dn - 1]))
        dn--;
    if (dn + 1 + pn + 1 > cap)
        return false;
    memcpy(out, dir, dn);
    out[dn] = '/';
    memcpy(out + dn + 1, path, pn + 1);
    return true;
}

} // namespace port
#endif
