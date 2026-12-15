/*
 * Running an arm64 Mach-O executable of vlink's making inside the calling
 * process, with no exec: macOS checks every new file's code signature the first
 * time it is executed or mapped executable (30 to 120 ms), which on thousands
 * of test programs is the whole run time.  The image is copied into memory
 * (__TEXT in a MAP_JIT mapping, the rest in plain pages beside it), its chained
 * fixups applied against libSystem, its initialisers and main called.
 */
#ifndef VTEST_MACHO_RUN_H
#define VTEST_MACHO_RUN_H
#ifdef __APPLE__

namespace vtest_macho
{

/* Loads the image at path and runs it with argv and envp; exits the process
   with main's value (through exit, so libSystem's atexit handlers and stdio
   flush) and so never returns true.  False when the image cannot be run this
   way (a format or import it does not know): nothing has run, the caller may
   exec it. */
bool image_run(const char *path, char **argv, char **envp);

enum class Outcome { NotLoaded, Exited, Signalled, TimedOut };

/* Runs the image here, in this process, and comes back: exit and atexit are the test's own (its handlers run at its
   exit, last first), a signal or the timeout ends it by a jump, and descriptors 0 (stdin_path, when given), 1 and 2
   are the files meanwhile.  *code: the exit status or the signal.  NotLoaded: nothing ran, the caller may run it
   as a process.  A crash is contained, but what the test did to this process (memory it freed twice, a handler it
   installed) is not undone.  One test at a time. */
Outcome run_in_process(const char *path, char **argv, char **envp,
                       const char *out_path, const char *err_path,
                       const char *stdin_path, int timeout_milliseconds,
                       int *code);

} // namespace vtest_macho
#endif
#endif
