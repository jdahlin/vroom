#ifndef VCC_HOST_FILE_H
#define VCC_HOST_FILE_H
/*
 * The host's file descriptors, paths and file mappings, Windows: port/fd.h is
 * the interface, this is one of its two implementations
 * (include/host-posix/host/file.h is the other).  Descriptors are the C
 * runtime's (_open, _read, ...), always in binary mode and not inherited by
 * child processes.  Paths are UTF-8 (the executables' manifest sets the
 * process code page).  Windows has no directory descriptors: a Dir is an
 * index into a table of directory paths (port/windows/directory.cpp), and a
 * path relative to it is joined onto that path.
 */
#include "port/file-chunk.h"
#include "common/attributes.h"
#include "host/posix.h"
#include <atomic>
#include <direct.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <windows.h>

namespace port
{

inline constexpr const char *NULL_DEVICE = "NUL";

inline constexpr int OPEN_READ = _O_RDONLY;
inline constexpr int OPEN_WRITE = _O_WRONLY;
inline constexpr int OPEN_RDWR = _O_RDWR;
inline constexpr int OPEN_CREATE = _O_CREAT;
inline constexpr int OPEN_TRUNC = _O_TRUNC;
inline constexpr int OPEN_EXCL = _O_EXCL;
inline constexpr int OPEN_APPEND = _O_APPEND;
inline constexpr int OPEN_NONBLOCK = 0; // no such flag on a file
inline constexpr int OPEN_CLOEXEC = _O_NOINHERIT;

inline constexpr int ACCESS_EXISTS = 0;
inline constexpr int ACCESS_READ = 4;
inline constexpr int ACCESS_WRITE = 2;
inline constexpr int ACCESS_EXEC = 0; // Windows has no execute bit: existence

/* an index into the directory table (a plain handle: copy it freely) */
struct Dir {
    int handle;
};
inline constexpr Dir CURRENT_DIR{-100};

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
    return (m & _S_IFMT) == _S_IFREG;
}
inline bool mode_is_directory(uint32_t m)
{
    return (m & _S_IFMT) == _S_IFDIR;
}

/* the directory table: dir_open registers a path, dir_path gives it back
   (nullptr for CURRENT_DIR or an unknown Dir) */
Dir dir_open(const char *path);
void dir_close(Dir dir);
const char *dir_path(Dir dir);

namespace detail
{
inline FileStat file_stat_of(const struct _stat64 &s)
{
    return {s.st_size,
            static_cast<uint32_t>(s.st_mode),
            0,
            static_cast<uint64_t>(s.st_dev),
            0,
            0,
            {s.st_mtime, 0}};
}
/* the file's identity (volume and index: what st_dev and st_ino are on POSIX)
   and its modification time to 100 ns, from an open handle */
inline void file_identity(HANDLE h, FileStat *out)
{
    BY_HANDLE_FILE_INFORMATION info;

    if (h == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(h, &info))
        return;
    out->st_dev = info.dwVolumeSerialNumber;
    out->st_ino =
        (static_cast<uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    uint64_t t =
        (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) |
        info.ftLastWriteTime.dwLowDateTime;
    out->st_mtim = {static_cast<time_t>(t / 10000000ull - 11644473600ull),
                    static_cast<long>(t % 10000000ull * 100)};
}
/* dir/path in out; false when it does not fit */
inline bool join_in_dir(Dir dir, const char *path, char *out, size_t cap)
{
    const char *base = dir_path(dir);
    int n;
    if (!base || path[0] == '/' || path[0] == '\\' ||
        (path[0] && path[1] == ':'))
        n = snprintf(out, cap, "%s", path);
    else
        n = snprintf(out, cap, "%s/%s", base, path);
    return n >= 0 && static_cast<size_t>(n) < cap;
}
} // namespace detail

inline int file_open(const char *path, int flags, int mode = 0666)
{
    int fd;
    errno_t e = _sopen_s(&fd, path, flags | _O_BINARY, _SH_DENYNO,
                         _S_IREAD | _S_IWRITE);
    if (e) {
        errno = e;
        return -1;
    }
    return fd;
}
inline int file_open_at(Dir dir, const char *path, int flags, int mode = 0666)
{
    char full[MAX_PATH * 4];
    if (!detail::join_in_dir(dir, path, full, sizeof full)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return file_open(full, flags, mode);
}
inline intptr_t file_read_bytes(int fd, void *p, size_t n)
{
    return _read(fd, p, static_cast<unsigned>(n > INT_MAX ? INT_MAX : n));
}
inline intptr_t file_pread_bytes(int fd, void *p, size_t n, int64_t at)
{
    int64_t here = _lseeki64(fd, 0, SEEK_CUR);
    if (here < 0 || _lseeki64(fd, at, SEEK_SET) < 0)
        return -1;
    intptr_t r = file_read_bytes(fd, p, n);
    _lseeki64(fd, here, SEEK_SET);
    return r;
}
inline intptr_t file_write_bytes(int fd, const void *p, size_t n)
{
    return _write(fd, p, static_cast<unsigned>(n > INT_MAX ? INT_MAX : n));
}
inline int file_close(int fd)
{
    return _close(fd);
}
inline int64_t file_seek(int fd, int64_t off, int whence)
{
    return _lseeki64(fd, off, whence);
}
inline int file_truncate(int fd, int64_t size)
{
    return _chsize_s(fd, size) ? -1 : 0;
}
inline bool file_lock_try(int fd)
{
    OVERLAPPED start = {};
    return LockFileEx(reinterpret_cast<HANDLE>(_get_osfhandle(fd)),
                      LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1,
                      0, &start);
}
inline void file_unlock(int fd)
{
    OVERLAPPED start = {};
    UnlockFileEx(reinterpret_cast<HANDLE>(_get_osfhandle(fd)), 0, 1, 0, &start);
}
inline int file_dup(int fd)
{
    return _dup(fd);
}
inline int file_dup_to(int fd, int to)
{
    return _dup2(fd, to);
}
inline bool file_is_terminal(int fd)
{
    return _isatty(fd) != 0;
}
/* Windows files have no permission bits to copy: nothing to do */
inline int file_set_mode(int, uint32_t)
{
    return 0;
}
inline int file_stat(int fd, FileStat *out)
{
    struct _stat64 s{};
    if (_fstat64(fd, &s))
        return -1;
    *out = detail::file_stat_of(s);
    detail::file_identity(reinterpret_cast<HANDLE>(_get_osfhandle(fd)), out);
    return 0;
}
/* One open and one query: the C runtime's _stat64 makes several system calls of its own (each a
   round trip on a network or virtio share), and a second open for the identity followed.  Symbolic
   links are followed, as _stat64 did. */
inline int path_stat(const char *path, FileStat *out)
{
    HANDLE h = CreateFileA(
        path, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        errno = ENOENT;
        if (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION)
            errno = EACCES;
        return -1;
    }
    if (GetFileType(h) ==
        FILE_TYPE_CHAR) { /* NUL, CON: a device, as /dev/null is */
        CloseHandle(h);
        *out = {0, _S_IFCHR | _S_IREAD | _S_IWRITE, 0, 0, 0, 0, {0, 0}};
        return 0;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool ok = GetFileInformationByHandle(h, &info) != 0;
    CloseHandle(h);
    if (!ok) {
        errno = EIO;
        return -1;
    }
    uint32_t mode = _S_IREAD;
    if (!(info.dwFileAttributes & FILE_ATTRIBUTE_READONLY))
        mode |= _S_IWRITE;
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        mode |= _S_IFDIR | _S_IEXEC;
    else
        mode |= _S_IFREG;
    uint64_t t =
        (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) |
        info.ftLastWriteTime.dwLowDateTime;
    *out = {
        (static_cast<int64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow,
        mode,
        (static_cast<uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
        info.dwVolumeSerialNumber,
        0,
        0,
        {static_cast<time_t>(t / 10000000ull - 11644473600ull),
         static_cast<long>(t % 10000000ull * 100)}};
    return 0;
}
/* as path_stat, but a junction or symbolic link (a reparse point) is not a directory: a walk must not go through it */
inline int path_stat_link(const char *path, FileStat *out)
{
    if (path_stat(path, out))
        return -1;
    DWORD attributes = GetFileAttributesA(path);
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        out->st_mode = (out->st_mode & ~static_cast<unsigned>(_S_IFMT)) |
                       static_cast<unsigned>(_S_IFREG);
    return 0;
}
inline uint32_t user_id()
{
    return 0; // no owners: every file is the caller's
}
inline int path_stat_at(Dir dir, const char *path, FileStat *out)
{
    char full[MAX_PATH * 4];
    if (!detail::join_in_dir(dir, path, full, sizeof full)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return path_stat(full, out);
}
inline int path_access(const char *path, int mode)
{
    /* (the file system says there is no NUL, which opens) */
    return strcmp(path, NULL_DEVICE) ? _access(path, mode) : 0;
}
inline int path_access_at(Dir dir, const char *path, int mode)
{
    char full[MAX_PATH * 4];
    if (!detail::join_in_dir(dir, path, full, sizeof full)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return _access(full, mode);
}
inline int path_rename_at(Dir dir, const char *from, const char *to)
{
    char a[MAX_PATH * 4], b[MAX_PATH * 4];
    if (!detail::join_in_dir(dir, from, a, sizeof a) ||
        !detail::join_in_dir(dir, to, b, sizeof b)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return MoveFileExA(a, b, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
}
inline int path_make_directory_at(Dir dir, const char *path, int = 0777)
{
    char full[MAX_PATH * 4];
    if (!detail::join_in_dir(dir, path, full, sizeof full)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return _mkdir(full);
}
inline int path_remove_at(Dir dir, const char *path)
{
    char full[MAX_PATH * 4];
    if (!detail::join_in_dir(dir, path, full, sizeof full)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return _unlink(full);
}
inline int path_remove(const char *path)
{
    return _unlink(path);
}
inline int path_rename(const char *from, const char *to)
{
    /* rename() fails when `to` exists; POSIX replaces it */
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
}
inline int path_remove_directory(const char *path)
{
    return _rmdir(path);
}
inline int path_make_directory(const char *path, int = 0777)
{
    return _mkdir(path);
}
inline char *path_real(const char *path, char *out)
{
    if (!_fullpath(out, path, MAX_PATH) || _access(out, 0))
        return nullptr;
    return out;
}
inline char *path_current_directory(char *out, size_t cap)
{
    return _getcwd(out, static_cast<int>(cap));
}
/* DIR's own path in out: out, or nullptr */
inline char *dir_absolute_path(Dir dir, char *out, size_t cap)
{
    const char *path = dir_path(dir);
    if (!path)
        return path_current_directory(out, cap);
    if (strlen(path) >= cap)
        return nullptr;
    memcpy(out, path, strlen(path) + 1);
    return out;
}
inline int path_change_directory(const char *path)
{
    return _chdir(path);
}
inline bool path_is_separator(char c)
{
    return c == '/' || c == '\\';
}
inline int process_id()
{
    return _getpid();
}
inline void sleep_microseconds(unsigned us)
{
    Sleep((us + 999) / 1000);
}

inline bool file_map_read(int fd, size_t, const void **p)
{
    HANDLE f = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
    HANDLE m = CreateFileMappingA(f, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!m) {
        errno = EINVAL;
        return false;
    }
    void *v = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(m); // the view keeps the mapping alive
    if (!v) {
        errno = ENOMEM;
        return false;
    }
    *p = v;
    return true;
}
/* (a view of a file copied on write would do: nothing asks for it yet) */
inline bool file_map_private_at(int, void *, size_t)
{
    return false;
}
inline void file_unmap_read(const void *p, size_t)
{
    UnmapViewOfFile(p);
}

/* the file's first `length` bytes copied to zeroed memory of `total` bytes
   (the mapping a POSIX host gets from the page cache); released with
   memory_unmap(p, total) */
inline const void *file_map_padded(int fd, size_t length, size_t total)
{
    char *at = static_cast<char *>(
        VirtualAlloc(nullptr, total, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!at)
        return nullptr;
    size_t done = 0;
    while (done < length) {
        int got = _read(fd, at + done, static_cast<unsigned>(length - done));
        if (got <= 0) {
            VirtualFree(at, 0, MEM_RELEASE);
            return nullptr;
        }
        done += static_cast<size_t>(got);
    }
    return at;
}

inline void *file_map_write(int fd, size_t size)
{
    HANDLE f = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
    ULARGE_INTEGER n;
    n.QuadPart = size;
    HANDLE m = CreateFileMappingA(f, nullptr, PAGE_READWRITE, n.HighPart,
                                  n.LowPart, nullptr);
    if (!m)
        return nullptr;
    void *v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, size);
    CloseHandle(m);
    return v;
}
inline bool file_unmap_write(void *p, size_t)
{
    return UnmapViewOfFile(p) != 0;
}

/* all the chunks, in order; false on a write error */
inline bool file_write_chunks(int fd, const FileChunk *chunks, int n)
{
    for (int i = 0; i < n; i++)
        if (file_write_bytes(fd, chunks[i].data, chunks[i].length) < 0)
            return false;
    return true;
}

/* The entry names of a directory, as the POSIX host's (dir_scan_open, dir_scan_next, dir_scan_close). */
struct DirScan {
    HANDLE find;
    WIN32_FIND_DATAA data;
    bool pending; /* the first name is in data */
};
inline bool dir_scan_open(DirScan *scan, const char *path)
{
    char pattern[PATH_MAX];

    snprintf(pattern, sizeof pattern, "%s\\*", path);
    scan->find = FindFirstFileA(pattern, &scan->data);
    scan->pending = scan->find != INVALID_HANDLE_VALUE;
    return scan->pending;
}
inline const char *dir_scan_next(DirScan *scan)
{
    if (scan->pending) {
        scan->pending = false;
        return scan->data.cFileName;
    }
    if (scan->find == INVALID_HANDLE_VALUE ||
        !FindNextFileA(scan->find, &scan->data))
        return nullptr;
    return scan->data.cFileName;
}
inline void dir_scan_close(DirScan *scan)
{
    if (scan->find != INVALID_HANDLE_VALUE)
        FindClose(scan->find);
}

/* A scratch file nothing else sees, as the POSIX host's: a file of the temporary directory, removed at the close. */
inline int file_temporary(const char *name, char *path, size_t cap,
                          bool = false)
{
    static std::atomic<long> counter;
    char directory[MAX_PATH];

    if (!GetTempPathA(sizeof directory, directory))
        return -1;
    long n = ++counter;
    snprintf(path, cap, "%svtest-%lu-%ld-%s", directory, GetCurrentProcessId(),
             n, name);
    return _open(path, _O_RDWR | _O_CREAT | _O_TRUNC | _O_BINARY | _O_NOINHERIT,
                 0666);
}
inline void file_temporary_close(int fd, const char *path)
{
    _close(fd);
    _unlink(path);
}

} // namespace port

/* POSIX's dprintf: formatted text to a descriptor, of any length */
inline int dprintf(int fd, const char *format, ...)
{
    char text[4096];
    va_list args;

    va_start(args, format);
    int n = vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (n < static_cast<int>(sizeof text)) {
        if (n < 0)
            return n;
        return _write(fd, text, static_cast<unsigned>(n));
    }
    const size_t size = static_cast<size_t>(n) + 1;
    auto *longer = static_cast<char *>(malloc(size));
    if (!longer)
        return -1;
    va_start(args, format);
    n = vsnprintf(longer, size, format, args);
    va_end(args);
    if (n > 0)
        n = _write(fd, longer, static_cast<unsigned>(n));
    free(longer);
    return n;
}
#endif
