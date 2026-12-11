#ifndef VCC_PORT_FD_H
#define VCC_PORT_FD_H
/*
 * File descriptors, paths and file mappings of the host.  The calls are the
 * host's own (<host/file.h>: POSIX or Windows, chosen by the include path, no
 * #ifdef); this is the list every host provides, in namespace port:
 *
 *   fd_open(path, flags, mode)        OPEN_READ, OPEN_WRITE, OPEN_RDWR | OPEN_CREATE,
 *   fd_open_at(dir, path, flags, ..)  OPEN_TRUNC, OPEN_EXCL, OPEN_APPEND,
 *                                     OPEN_NONBLOCK, OPEN_CLOEXEC; -1 with errno set
 *   fd_read, fd_pread, fd_write       like read(2), pread(2), write(2)
 *   fd_close, fd_seek, fd_truncate, fd_dup, fd_dup_to, fd_is_terminal
 *   fd_stat, path_stat, path_stat_at  fill a FileStat (the names of struct stat:
 *                                     st_size, st_mode, st_ino, st_dev, st_uid, st_mtim)
 *   mode_is_regular, mode_is_directory
 *   path_access, path_remove, path_rename (replaces), path_make_directory,
 *   path_real, path_current_directory, path_change_directory, path_is_separator
 *   Dir, CURRENT_DIR, dir_open, dir_close   a directory that paths are taken from
 *   process_id, sleep_microseconds
 *   fd_map_read, file_unmap_read      a file mapped read-only
 *   fd_map_padded                     a file read-only with zero bytes after it (memory_unmap)
 *   fd_map_write, file_unmap_write    a file extended and mapped for writing, shared
 *   path_remove_at                    remove a path relative to a Dir
 *   fd_printf(fd, format, ...)        dprintf: formatted text to a descriptor
 *
 * port/file.h builds whole-file reads, writes and mappings on these.  What a
 * host cannot do is a no-op of the same signature (OPEN_NONBLOCK is 0 on a
 * Windows file), never a conditional at the call site.
 */
#include "common/attributes.h"
#include <host/file.h>
#include <array>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

namespace port
{

/* text formatted to a descriptor (dprintf, which MSVC's C runtime lacks); the
   bytes written, or a negative number when it fails */
VFORMAT(2, 3) inline int fd_printf(int fd, const char *format, ...)
{
    std::array<char, 1024> small{};
    va_list args;
    va_start(args, format);
    int n = vsnprintf(small.data(), small.size(), format, args);
    va_end(args);
    if (n < 0)
        return n;
    char *text = small.data();
    if (static_cast<size_t>(n) >= small.size()) {
        text = static_cast<char *>(malloc(static_cast<size_t>(n) + 1));
        if (!text)
            return -1;
        va_start(args, format);
        vsnprintf(text, static_cast<size_t>(n) + 1, format, args);
        va_end(args);
    }
    auto done = fd_write(fd, text, static_cast<size_t>(n));
    if (text != small.data())
        free(text);
    if (done < 0)
        return -1;
    return n;
}

} // namespace port
#endif
