#ifndef VCC_HOST_FILE_H
#define VCC_HOST_FILE_H
/*
 * The host's file descriptors, paths and file mappings, POSIX: port/fd.h is
 * the interface, this is one of its two implementations
 * (include/host-windows/host/file.h is the other).  Thin inline wrappers: the
 * descriptor is the kernel's, a Dir is a descriptor of a directory.
 */
#include "common/bytes.h"
#include "host/memory.h"
#include "port/file-chunk.h"
#include <sys/uio.h>
#include <algorithm>
#include <array>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace port
{

inline constexpr const char *NULL_DEVICE = "/dev/null";

inline constexpr int OPEN_READ = O_RDONLY;
inline constexpr int OPEN_WRITE = O_WRONLY;
inline constexpr int OPEN_RDWR = O_RDWR;
inline constexpr int OPEN_CREATE = O_CREAT;
inline constexpr int OPEN_TRUNC = O_TRUNC;
inline constexpr int OPEN_EXCL = O_EXCL;
inline constexpr int OPEN_APPEND = O_APPEND;
inline constexpr int OPEN_NONBLOCK = O_NONBLOCK;
inline constexpr int OPEN_CLOEXEC = O_CLOEXEC;

inline constexpr int ACCESS_EXISTS = F_OK;
inline constexpr int ACCESS_READ = R_OK;
inline constexpr int ACCESS_WRITE = W_OK;
inline constexpr int ACCESS_EXEC = X_OK;

/* a directory that relative paths are taken from: a descriptor here.  A
   plain handle (copy it freely); Directory, in port/fd.h, owns one. */
struct Dir {
    int handle;
};
inline constexpr Dir CURRENT_DIR{AT_FDCWD};

/* what vcc reads of stat(2): the same names on every host */
struct FileStat {
    int64_t st_size;
    uint32_t st_mode;
    uint64_t st_ino;
    uint64_t st_dev;
    uint32_t st_uid;
    uint32_t st_gid;
    timespec st_mtim;
};

inline bool mode_is_regular(uint32_t m)
{
    return S_ISREG(m);
}
inline bool mode_is_directory(uint32_t m)
{
    return S_ISDIR(m);
}

namespace detail
{
/* the modification time: Darwin names the member st_mtimespec */
inline timespec file_stat_mtime(const struct stat &s)
{
#ifdef __APPLE__
    return s.st_mtimespec;
#else
    return s.st_mtim;
#endif
}
inline FileStat file_stat_of(const struct stat &s)
{
    return {.st_size = s.st_size,
            .st_mode = s.st_mode,
            .st_ino = s.st_ino,
            .st_dev = static_cast<uint64_t>(s.st_dev),
            .st_uid = s.st_uid,
            .st_gid = s.st_gid,
            .st_mtim = file_stat_mtime(s)};
}
} // namespace detail

inline int file_open(const char *path, int flags, int mode = 0666)
{
    return open(path, flags, mode);
}
inline int file_open_at(Dir dir, const char *path, int flags, int mode = 0666)
{
    return openat(dir.handle, path, flags, mode);
}
/* a directory to take paths from; handle -1 and errno set when it fails */
inline Dir dir_open(const char *path)
{
    return {open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
}
inline void dir_close(Dir dir)
{
    close(dir.handle);
}
inline intptr_t file_read_bytes(int fd, void *p, size_t n)
{
    return read(fd, p, n);
}
inline intptr_t file_pread_bytes(int fd, void *p, size_t n, int64_t at)
{
    return pread(fd, p, n, at);
}
inline intptr_t file_write_bytes(int fd, const void *p, size_t n)
{
    return write(fd, p, n);
}
inline int file_close(int fd)
{
    return close(fd);
}
inline int64_t file_seek(int fd, int64_t off, int whence)
{
    return lseek(fd, off, whence);
}
inline int file_truncate(int fd, int64_t size)
{
    return ftruncate(fd, size);
}
inline bool file_lock_try(int fd)
{
    return !flock(fd, LOCK_EX | LOCK_NB);
}
inline void file_unlock(int fd)
{
    flock(fd, LOCK_UN);
}
inline int file_dup(int fd)
{
    return dup(fd);
}
inline int file_dup_to(int fd, int to)
{
    return dup2(fd, to);
}
inline bool file_is_terminal(int fd)
{
    return isatty(fd) != 0;
}
/* 0, or -1 with errno set */
/* the permission bits of an open file (the mode & 07777 of a FileStat) */
inline int file_set_mode(int fd, uint32_t mode)
{
    return fchmod(fd, static_cast<mode_t>(mode));
}
inline int file_stat(int fd, FileStat *out)
{
    struct stat s{};
    if (fstat(fd, &s))
        return -1;
    *out = detail::file_stat_of(s);
    return 0;
}
inline int path_stat(const char *path, FileStat *out)
{
    struct stat s{};
    if (stat(path, &s))
        return -1;
    *out = detail::file_stat_of(s);
    return 0;
}
/* as path_stat, without following a final symbolic link */
inline int path_stat_link(const char *path, FileStat *out)
{
    struct stat s{};
    if (lstat(path, &s))
        return -1;
    *out = detail::file_stat_of(s);
    return 0;
}
inline uint32_t user_id()
{
    return getuid();
}
inline int path_stat_at(Dir dir, const char *path, FileStat *out)
{
    struct stat s{};
    if (fstatat(dir.handle, path, &s, 0))
        return -1;
    *out = detail::file_stat_of(s);
    return 0;
}
inline int path_access(const char *path, int mode)
{
    return access(path, mode);
}
inline int path_access_at(Dir dir, const char *path, int mode)
{
    return faccessat(dir.handle, path, mode, 0);
}
inline int path_rename_at(Dir dir, const char *from, const char *to)
{
    return renameat(dir.handle, from, dir.handle, to);
}
inline int path_make_directory_at(Dir dir, const char *path, int mode = 0777)
{
    return mkdirat(dir.handle, path, static_cast<mode_t>(mode));
}
inline int path_remove_at(Dir dir, const char *path)
{
    return unlinkat(dir.handle, path, 0);
}
inline int path_remove(const char *path)
{
    return unlink(path);
}
inline int path_rename(const char *from, const char *to)
{
    return rename(from, to);
}
inline int path_remove_directory(const char *path)
{
    return rmdir(path);
}
inline int path_make_directory(const char *path, int mode = 0777)
{
    return mkdir(path, static_cast<mode_t>(mode));
}
/* the absolute path with symbolic links resolved, in out (at least PATH_MAX
   bytes): out, or nullptr with errno set */
inline char *path_real(const char *path, char *out)
{
    return realpath(path, out);
}
inline char *path_current_directory(char *out, size_t cap)
{
    return getcwd(out, cap);
}
/* DIR's own path in out: out, or nullptr */
inline char *dir_absolute_path(Dir dir, char *out, size_t cap)
{
    if (dir.handle == AT_FDCWD)
        return getcwd(out, cap);
#ifdef F_GETPATH
    if (cap < PATH_MAX || fcntl(dir.handle, F_GETPATH, out))
        return nullptr;
    return out;
#else
    std::array<char, 64> link = {};
    snprintf(link.data(), link.size(), "/proc/self/fd/%d", dir.handle);
    ssize_t n = readlink(link.data(), out, cap - 1);
    if (n <= 0)
        return nullptr;
    out[n] = 0;
    return out;
#endif
}
inline int path_change_directory(const char *path)
{
    return chdir(path);
}
inline bool path_is_separator(char c)
{
    return c == '/';
}
inline int process_id()
{
    return static_cast<int>(getpid());
}
inline void sleep_microseconds(unsigned us)
{
    usleep(us);
}

/* a whole file mapped read-only: its n bytes at *p (n > 0), or false with
   errno set; the caller closes fd */
inline bool file_map_read(int fd, size_t n, const void **p)
{
    void *m = mmap(nullptr, n, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m == MAP_FAILED)
        return false;
    *p = m;
    return true;
}
/* the file's n bytes at exactly `at`, if that range is free: writable, and what
   is written is this process's alone (memory_unmap) */
inline bool file_map_private_at(int fd, void *at, size_t n)
{
    void *m = mmap(at, n, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd, 0);
    if (m == MAP_FAILED)
        return false;
    if (m != at) {
        munmap(m, n);
        return false;
    }
    return true;
}
inline void file_unmap_read(const void *p, size_t n)
{
    if (!p) /* (as memory_unmap) */
        return;
    munmap(const_cast<void *>(p), n);
}

/* the file's first `length` bytes in a mapping of `total` bytes (a multiple
   of the page size, > length) whose rest is zero, read-only; released with
   memory_unmap(p, total); nullptr with errno set when it fails */
inline const void *file_map_padded(int fd, size_t length, size_t total)
{
    void *at =
        mmap(nullptr, total, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (at == MAP_FAILED)
        return nullptr;
    auto page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    size_t pages = common::align_up_power(length, page);
    if (mmap(at, pages, PROT_READ, MAP_PRIVATE | MAP_FIXED, fd, 0) ==
        MAP_FAILED) {
        munmap(at, total);
        return nullptr;
    }
    return at;
}

/* a file of `size` bytes (already extended) mapped for writing, shared with
   the file; released with file_unmap_write */
inline void *file_map_write(int fd, size_t size)
{
    void *m = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED)
        return nullptr;
    return m;
}
inline bool file_unmap_write(void *p, size_t size)
{
    if (!p) /* (as memory_unmap) */
        return true;
    return munmap(p, size) == 0;
}

/* all the chunks, in order, as few system calls as the host allows; false on a write error */
inline bool file_write_chunks(int fd, const FileChunk *chunks, int n)
{
    static_assert(sizeof(FileChunk) == sizeof(iovec));
    for (int i = 0; i < n;) {
        int m = std::min(n - i, 1024);
        std::array<iovec, 1024> vec{};

        for (size_t j = 0; j < static_cast<size_t>(m); j++)
            vec[j] = {.iov_base = const_cast<void *>(
                          chunks[static_cast<size_t>(i) + j].data),
                      .iov_len = chunks[static_cast<size_t>(i) + j].length};
        auto w = writev(fd, vec.data(), m);

        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0)
            return false;
        /* partial writes: finish the rest one by one, each of them in as
           many writes as it takes */
        auto done = static_cast<size_t>(w);

        for (int j = 0; j < m; j++) {
            size_t l = chunks[i + j].length;

            if (done >= l) {
                done -= l;
                continue;
            }
            while (done < l) {
                intptr_t more = file_write_bytes(
                    fd, static_cast<const char *>(chunks[i + j].data) + done,
                    l - done);

                if (more < 0 && errno == EINTR)
                    continue;
                if (more <= 0) {
                    if (more == 0)
                        errno = EIO;
                    return false;
                }
                done += static_cast<size_t>(more);
            }
            done = 0;
        }
        i += m;
    }
    return true;
}

/*
 * The entry names of a directory, one at a time (dir_scan_open, dir_scan_next, dir_scan_close): the name, or null at
 * the end; "." and ".." are among them.
 */
struct DirScan {
    DIR *dir;
};
inline bool dir_scan_open(DirScan *scan, const char *path)
{
    scan->dir = opendir(path);
    return scan->dir != nullptr;
}
inline const char *dir_scan_next(DirScan *scan)
{
    dirent *entry = readdir(scan->dir);

    if (!entry)
        return nullptr;
    return entry->d_name;
}
inline void dir_scan_close(DirScan *scan)
{
    closedir(scan->dir);
}

/*
 * A scratch file nothing else sees: file_temporary(name, path, cap) opens one for reading and writing and fills
 * `path` with a name another open (a tool in this process) can use while the descriptor is open;
 * file_temporary_close(fd, path) closes and discards it.  `reopened`: it is opened by that name more than once at a
 * time, each to read all of it (a file that includes itself).
 */
inline int file_temporary(const char *name, char *path, size_t cap,
                          [[maybe_unused]] bool reopened = false)
{
#ifdef __linux__
    int fd = memfd_create(name, 0);

    if (fd >= 0)
        snprintf(path, cap, "/proc/self/fd/%d", fd);
    return fd;
#else
    /* (no memfd_create here: a file in the temporary directory, unlinked at once; /dev/fd/N names it, but each open of
       that goes on where the last one read to: one to be opened again keeps its own name until the close) */
    const char *directory = getenv("TMPDIR");
    std::array<char, 4096> pattern = {};

    if (!directory || !*directory)
        directory = "/tmp";
    snprintf(pattern.data(), pattern.size(), "%s/%s.XXXXXX", directory, name);
    int fd = mkstemp(pattern.data());

    if (fd >= 0 && reopened) {
        snprintf(path, cap, "%s", pattern.data());
    } else if (fd >= 0) {
        unlink(pattern.data());
        snprintf(path, cap, "/dev/fd/%d", fd);
    }
    return fd;
#endif
}
inline void file_temporary_close(int fd, [[maybe_unused]] const char *path)
{
    close(fd);
#ifndef __linux__
    if (strncmp(path, "/dev/fd/", 8) != 0)
        unlink(path);
#endif
}

} // namespace port
#endif
