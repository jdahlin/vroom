/*
 * What a failure (common/fail.h) needs from the host, installed before main:
 * where its message goes and the mutexes a jump leaves behind (port/sync.h).
 * A program that links common/fail.cpp links this file too: without it a
 * failure ends with the right status and no message.
 */
#include "common/fail.h"
#include "common/startup.h"
#include "port/fd.h"
#include "port/sync.h"

namespace port
{

static void failure_print(int fd, const char *label, const char *message)
{
    dprintf(fd, "%s%s\n", label, message);
}

static void failure_install()
{
    common::failure_host_set({.print = failure_print,
                              .locks_held = port::mutexes_held,
                              .locks_release = port::mutexes_release});
}

static common::AtStartup failure_startup{failure_install};

} // namespace port
