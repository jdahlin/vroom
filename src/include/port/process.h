/*
 * Running another program (<host/process.h> implements these: posix_spawn and
 * waitpid; CreateProcess).
 *
 *   process_run(path, argv)         start it with the argument vector (argv[0]
 *                                   included, null-terminated), wait, return
 *                                   its exit status (1 if it did not run)
 *   process_run_in(path, argv, directory, output_fd)
 *                                   the same in a working directory, standard
 *                                   output and error to a descriptor (-1: ours)
 *   ChildProcess, process_start(path, argv, &child, directory, in_fd, out_fd,
 *   err_fd)                         start it without waiting; a descriptor -1
 *                                   is ours, a directory null is ours
 *   process_start_unprivileged(...) the same, but what root starts runs as
 *                                   `nobody` (Linux)
 *   process_give_unprivileged(path) make a file or directory that user's; true
 *                                   when there is nothing to do
 *   process_wait(&child, ms, &exit) wait up to ms (-1: for ever); false while
 *                                   it runs, else `exit` says how it ended
 *   process_kill(&child)            end it (and process_wait it)
 *   process_executable(out, cap)    the running program's own path (separators
 *                                   "/"): its length, -1 if unknown
 *   process_environment()           "NAME=value" each, then a null
 *   host_machine(&machine)          the CPU and OS names the tools use
 */
#ifndef VCC_PORT_PROCESS_H
#define VCC_PORT_PROCESS_H
#include <host/process.h>
#endif
