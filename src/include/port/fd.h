#ifndef VCC_PORT_FD_H
#define VCC_PORT_FD_H
/*
 * File descriptors, paths and file mappings of the host.  The calls are the
 * host's own (<host/file.h>: POSIX or Windows, chosen by the include path, no
 * #ifdef); this is the list every host provides, in namespace port:
 *
 *   file_open(path, flags, mode)        the host's own open (the OPEN_* flags; callers
 *   file_open_at(dir, path, flags, ..)  use the intent-named functions below),
 *                                     OPEN_NONBLOCK, OPEN_CLOEXEC; -1 with errno set
 *   file_lock_try, file_unlock          an exclusive lock on an open file, which ends with the last
 *                                     descriptor of it (true: it is held)
 *   file_read_bytes, file_pread_bytes, file_write_bytes       like read(2), pread(2), write(2)
 *   file_close, file_seek, file_truncate, file_dup, file_dup_to, file_is_terminal
 *   file_stat, path_stat, path_stat_at  fill a FileStat (the names of struct stat:
 *                                     st_size, st_mode, st_ino, st_dev, st_uid, st_mtim)
 *   mode_is_regular, mode_is_directory
 *   path_access, path_remove, path_rename (replaces), path_make_directory,
 *   path_real, path_current_directory, path_change_directory, path_is_separator
 *   Dir, CURRENT_DIR, dir_open, dir_close   a directory that paths are taken from
 *   dir_absolute_path                   its path
 *   DirScan, dir_scan_open, dir_scan_next, dir_scan_close   the entry names of a directory
 *   file_temporary, file_temporary_close   a scratch file, with a path other opens can use
 *   NULL_DEVICE                         the path that discards writes and reads nothing
 *   process_id, sleep_microseconds
 *   file_map_read, file_unmap_read      a file mapped read-only
 *   file_map_padded                     a file read-only with zero bytes after it (memory_unmap)
 *   file_map_write, file_unmap_write    a file extended and mapped for writing, shared
 *   path_remove_at                    remove a path relative to a Dir
 *   path_is_special_at                a device, a pipe, ...: written where it is
 *   dprintf (POSIX name; include/host-windows/host/file.h shims it)
 *
 * port/file.h builds whole-file reads, writes and mappings on these.  What a
 * host cannot do is a no-op of the same signature (OPEN_NONBLOCK is 0 on a
 * Windows file), never a conditional at the call site.
 */
#include "port/file-chunk.h"
#include <host/file.h>

namespace port
{

/*
 * Opening by intent: a descriptor, or -1 with errno set.  Never inherited by
 * child processes.  `mode` is the permission bits of a created file.
 *
 *   file_open_read          an existing file, to read
 *   file_open_write         an existing file, to write (/dev/null, say)
 *   file_open_readwrite     an existing file, both
 *   file_create             write; create it, or empty what is there
 *   file_create_exclusive   write; create it, fail if it exists (temporaries)
 *   file_create_readwrite   both; create it, keep what is there (lock files)
 *   file_append             write at the end; create it
 *   ..._at                  the path relative to a Dir
 */
inline int file_open_read(const char *path)
{
    return file_open(path, OPEN_READ | OPEN_CLOEXEC);
}
inline int file_open_read_at(Dir dir, const char *path)
{
    return file_open_at(dir, path, OPEN_READ | OPEN_CLOEXEC);
}
inline int file_open_write(const char *path)
{
    return file_open(path, OPEN_WRITE | OPEN_CLOEXEC);
}
inline int file_create(const char *path, int mode = 0666)
{
    return file_open(path, OPEN_WRITE | OPEN_CREATE | OPEN_TRUNC | OPEN_CLOEXEC,
                     mode);
}
inline int file_create_at(Dir dir, const char *path, int mode = 0666)
{
    return file_open_at(
        dir, path, OPEN_WRITE | OPEN_CREATE | OPEN_TRUNC | OPEN_CLOEXEC, mode);
}
inline int file_append(const char *path, int mode = 0666)
{
    return file_open(
        path, OPEN_WRITE | OPEN_CREATE | OPEN_APPEND | OPEN_CLOEXEC, mode);
}
/* `path` is there and is no regular file (/dev/null, a pipe, a link to one):
   an output is written to it, where a rename or a removal would replace it */
inline bool path_is_special_at(Dir dir, const char *path)
{
    FileStat st{};
    return !path_stat_at(dir, path, &st) && !mode_is_regular(st.st_mode);
}
inline int file_create_readwrite(const char *path, int mode = 0666)
{
    return file_open(path, OPEN_RDWR | OPEN_CREATE | OPEN_CLOEXEC, mode);
}
inline int file_create_exclusive(const char *path, int mode = 0666)
{
    return file_open(path, OPEN_WRITE | OPEN_CREATE | OPEN_EXCL | OPEN_CLOEXEC,
                     mode);
}
inline int file_create_readwrite_exclusive_at(Dir dir, const char *path,
                                              int mode = 0666)
{
    return file_open_at(
        dir, path, OPEN_RDWR | OPEN_CREATE | OPEN_EXCL | OPEN_CLOEXEC, mode);
}

/*
 * File: an open descriptor that closes itself.  Move-only; it converts to the
 * raw descriptor where an interface still takes an int, and release() hands
 * the descriptor on (to a child process, a mapping that outlives it, a
 * socket).  The factories are the intent-named openers above; an open that
 * failed is false and has errno set.
 *
 *   port::File f = port::File::open_read(path);
 *   if (!f) return error;
 *   f.read(buf, n); f.stat(&st); f.close();   // or let the destructor
 */
class File
{
  public:
    File() = default;
    File(int fd)
        : fd_(fd) // NOLINT(google-explicit-constructor): an int from the host layer
    {
    }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    File(File &&other) noexcept : fd_(other.release())
    {
    }
    File &operator=(File &&other) noexcept
    {
        if (this != &other) {
            close();
            fd_ = other.release();
        }
        return *this;
    }
    File &operator=(int fd)
    {
        close();
        fd_ = fd;
        return *this;
    }
    ~File()
    {
        close();
    }

    static File open_read(const char *path)
    {
        return {file_open_read(path)};
    }
    static File open_read_at(Dir dir, const char *path)
    {
        return {file_open_read_at(dir, path)};
    }
    static File create(const char *path, int mode = 0666)
    {
        return {file_create(path, mode)};
    }
    static File create_at(Dir dir, const char *path, int mode = 0666)
    {
        return {file_create_at(dir, path, mode)};
    }

    explicit operator bool() const
    {
        return fd_ >= 0;
    }
    operator int()
        const // NOLINT(google-explicit-constructor): the raw descriptor, for interfaces that take an int
    {
        return fd_;
    }
    int get() const
    {
        return fd_;
    }
    int release()
    {
        int fd = fd_;
        fd_ = -1;
        return fd;
    }
    /* close now: the destructor then finds nothing */
    void close()
    {
        if (fd_ >= 0)
            file_close(fd_);
        fd_ = -1;
    }

    intptr_t read(void *p, size_t n) const
    {
        return file_read_bytes(fd_, p, n);
    }
    intptr_t write(const void *p, size_t n) const
    {
        return file_write_bytes(fd_, p, n);
    }
    int64_t seek(int64_t offset, int whence) const
    {
        return file_seek(fd_, offset, whence);
    }
    int truncate(int64_t size) const
    {
        return file_truncate(fd_, size);
    }
    int stat(FileStat *out) const
    {
        return file_stat(fd_, out);
    }

  private:
    int fd_ = -1;
};

/*
 * Directory: a directory that closes itself, the base of the `_at` calls
 * (relative paths are taken from it).  Move-only; dir() is the plain handle
 * the functions take, valid while the Directory lives.
 */
class Directory
{
  public:
    Directory() = default;
    explicit Directory(const char *path) : dir_(dir_open(path))
    {
    }
    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;
    Directory(Directory &&other) noexcept : dir_(other.dir_)
    {
        other.dir_ = Dir{-1};
    }
    Directory &operator=(Directory &&other) noexcept
    {
        if (this != &other) {
            close();
            dir_ = other.dir_;
            other.dir_ = Dir{-1};
        }
        return *this;
    }
    ~Directory()
    {
        close();
    }

    /* the process's current directory: not owned, nothing to close */
    static Dir current()
    {
        return CURRENT_DIR;
    }

    explicit operator bool() const
    {
        return dir_.handle >= 0;
    }
    Dir dir() const
    {
        return dir_;
    }
    void close()
    {
        if (dir_.handle >= 0)
            dir_close(dir_);
        dir_ = Dir{-1};
    }

  private:
    Dir dir_{-1};
};

/*
 * DirList: the entry names of a directory, closed with the object:
 * `for (port::DirList list(path); const char *name = list.next();)`; "." and ".." are among them, and a
 * directory that cannot be opened is a false list.
 */
class DirList
{
  public:
    explicit DirList(const char *path) : open_(dir_scan_open(&scan_, path))
    {
    }
    DirList(const DirList &) = delete;
    DirList &operator=(const DirList &) = delete;
    ~DirList()
    {
        if (open_)
            dir_scan_close(&scan_);
    }
    explicit operator bool() const
    {
        return open_;
    }
    const char *next()
    {
        if (!open_)
            return nullptr;
        return dir_scan_next(&scan_);
    }

  private:
    DirScan scan_{};
    bool open_;
};

} // namespace port
#endif
