/* fixdep.h: the entry point of fixdep, which turns a compiler's dependency file into kbuild's .cmd file. */
#ifndef VCC_FIXDEP_H
#define VCC_FIXDEP_H

namespace utils
{
/*
 * scripts/basic/fixdep DEPFILE TARGET CMDLINE > CMDFILE; rm -f DEPFILE,
 * in process (relative paths against cwd).  Returns fixdep's exit status;
 * messages go to errfd.
 */
int fixdep_run(const char *cwd, const char *depfile, const char *target,
               const char *cmdline, const char *cmdfile, int errfd);

} // namespace utils
#endif
