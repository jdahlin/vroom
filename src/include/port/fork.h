/*
 * fork.h: a process that goes on as several.
 *
 *   fork_possible()            whether there is such a thing (not on Windows)
 *   process_fork()             0: this is the new one; -1: there is none.  The
 *                              caller has one thread
 *   forked_wait()              until one of this process's has ended; false:
 *                              there is none left
 *   forked_end()               ends a new one: nothing of the first's is
 *                              written or run a second time
 *   forked_memory(size)        zeroed, which all of them see; null: none
 *   forked_error_to(file)      a new one's standard error goes there
 */
#ifndef VCC_PORT_FORK_H
#define VCC_PORT_FORK_H
#include <stddef.h>

namespace port
{

bool fork_possible();
int process_fork();
bool forked_wait();
[[noreturn]] void forked_end();
void *forked_memory(size_t size);
bool forked_error_to(int file);

} // namespace port
#endif
