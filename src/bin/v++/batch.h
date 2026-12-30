/*
 * batch.h: many commands of clang's in one process, on many threads.
 *
 * Purpose: a test of what compiles share (files, macros, declarations, names):
 * in a batch each must give what it gives alone.
 * Boundary: a test's tool.  A build is vbuild's to run.
 */
#ifndef VCC_BIN_VXX_BATCH_H
#define VCC_BIN_VXX_BATCH_H

#include "command/command.h"

namespace vxx
{

/* `line`: PROGRAM --batch FILE [-j N] [-C DIR] [--cmp] [--batch-err].  FILE has a
   command a line, its words separated by \x1f; the first is no word but a file
   of tokens, which --cmp compares the command's with.  0: all succeeded */
[[nodiscard]] int batch_run(const command::CommandLine &line);

} // namespace vxx
#endif
