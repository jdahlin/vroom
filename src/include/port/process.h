/*
 * Running another program: port::process_run(path, argv) starts it with the
 * given argument vector (argv[0] included, null-terminated), waits, and
 * returns its exit status (1 if it did not run).  <host/process.h>
 * implements it (posix_spawn + waitpid; CreateProcess).
 */
#ifndef VCC_PORT_PROCESS_H
#define VCC_PORT_PROCESS_H
#include <host/process.h>
#endif
