#ifndef VCC_HOST_POSIX_H
#define VCC_HOST_POSIX_H
/*
 * POSIX and GNU names the Windows C runtime lacks, under their own names:
 * the compile line force-includes this header (/FIhost/posix.h) so that code
 * written against the POSIX names needs no #ifdef.  Names the runtime has
 * under another spelling forward to it; the rest are small functions.
 * (dprintf, mmap and the file API are host/file.h and host/memory.h.)
 */
#include <float.h>
#include <malloc.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using ssize_t = intptr_t;
inline constexpr size_t PATH_MAX = 4096;

inline int strcasecmp(const char *a, const char *b)
{
    return _stricmp(a, b);
}
inline int strncasecmp(const char *a, const char *b, size_t n)
{
    return _strnicmp(a, b, n);
}

inline char *strndup(const char *s, size_t n)
{
    size_t length = strnlen(s, n);
    char *copy = static_cast<char *>(malloc(length + 1));

    if (!copy)
        return nullptr;
    memcpy(copy, s, length);
    copy[length] = 0;
    return copy;
}

inline char *strtok_r(char *s, const char *delimiters, char **state)
{
    return strtok_s(s, delimiters, state);
}

/* the names the C runtime has under its own header */
#include <windows.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#include <sys/types.h>

#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#define S_ISLNK(m) 0 /* (no link has a type of its own here) */
#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 0 /* Windows has no execute bit: existence */

/* the status of system() and pclose() is the exit code itself here */
#define WIFEXITED(status) 1
#define WEXITSTATUS(status) (status)
#define WIFSIGNALED(status) 0
#define WTERMSIG(status) 0

inline int mkdir(const char *path, int)
{
    return _mkdir(path);
}
inline int setenv(const char *name, const char *value, int overwrite)
{
    if (!overwrite && getenv(name))
        return 0;
    /* (the CRT's copy and Windows' own, which a child is started with) */
    if (_putenv_s(name, value) || !SetEnvironmentVariableA(name, value))
        return -1;
    return 0;
}
/* a directory made from a template ending in XXXXXX, which is replaced by what makes it unique */
inline char *mkdtemp(char *pattern)
{
    if (_mktemp_s(pattern, strlen(pattern) + 1) || _mkdir(pattern))
        return nullptr;
    return pattern;
}
inline int unsetenv(const char *name)
{
    if (_putenv_s(name, "") || !SetEnvironmentVariableA(name, nullptr))
        return -1;
    return 0;
}
inline char *realpath(const char *path, char *out)
{
    if (_access(path, 0))
        return nullptr;
    return _fullpath(out, path, PATH_MAX); /* (a null out is allocated) */
}
inline FILE *popen(const char *command, const char *mode)
{
    return _popen(command, mode);
}
inline int pclose(FILE *f)
{
    return _pclose(f);
}
inline int lstat(const char *path, struct stat *out)
{
    return stat(path,
                out); /* (no symbolic link is a file of its own to look at) */
}
/* what a host cannot do is a no-op of the same signature: no alarm signal here, the callers' own timeouts decide */
inline unsigned alarm(unsigned)
{
    return 0;
}
inline int usleep(unsigned microseconds)
{
    Sleep((microseconds + 999) / 1000);
    return 0;
}
inline int link(const char *existing, const char *added)
{
    return CreateHardLinkA(added, existing, nullptr) ? 0 : -1;
}
inline int ftruncate(int fd, long long size)
{
    return _chsize_s(fd, size) ? -1 : 0;
}

#include <host/posix-missing.h>
#endif
