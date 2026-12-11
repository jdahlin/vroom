#ifndef VCC_PORT_FD_H
#define VCC_PORT_FD_H
/*
 * File descriptors, paths and file mappings of the host.  The calls are the
 * host's own (<host/file.h>: POSIX or Windows, chosen by the include path, no
 * #ifdef); this is the list every host provides, in namespace port:
 *
 *   file_open(path, flags, mode)        OPEN_READ, OPEN_WRITE, OPEN_RDWR | OPEN_CREATE,
 *   file_open_at(dir, path, flags, ..)  OPEN_TRUNC, OPEN_EXCL, OPEN_APPEND,
 *                                     OPEN_NONBLOCK, OPEN_CLOEXEC; -1 with errno set
 *   file_read_bytes, file_pread_bytes, file_write_bytes       like read(2), pread(2), write(2)
 *   file_close, file_seek, file_truncate, file_dup, file_dup_to, file_is_terminal
 *   file_stat, path_stat, path_stat_at  fill a FileStat (the names of struct stat:
 *                                     st_size, st_mode, st_ino, st_dev, st_uid, st_mtim)
 *   mode_is_regular, mode_is_directory
 *   path_access, path_remove, path_rename (replaces), path_make_directory,
 *   path_real, path_current_directory, path_change_directory, path_is_separator
 *   Dir, CURRENT_DIR, dir_open, dir_close   a directory that paths are taken from
 *   process_id, sleep_microseconds
 *   file_map_read, file_unmap_read      a file mapped read-only
 *   file_map_padded                     a file read-only with zero bytes after it (memory_unmap)
 *   file_map_write, file_unmap_write    a file extended and mapped for writing, shared
 *   path_remove_at                    remove a path relative to a Dir
 *   dprintf (POSIX name; include/host-windows/host/file.h shims it)
 *
 * port/file.h builds whole-file reads, writes and mappings on these.  What a
 * host cannot do is a no-op of the same signature (OPEN_NONBLOCK is 0 on a
 * Windows file), never a conditional at the call site.
 */
#include <host/file.h>
#endif
