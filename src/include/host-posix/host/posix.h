#ifndef VCC_HOST_POSIX_H
#define VCC_HOST_POSIX_H
/*
 * The POSIX names code asks for with one include, `<host/posix.h>`: on a POSIX host the system headers that
 * declare them; on Windows (include/host-windows/host/posix.h, also force-included by the compile line) the same
 * names over the C runtime.  Code that needs more than the names (a process, a directory, a mapping) goes
 * through port/.
 */
#include <fcntl.h>
#include <fnmatch.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
