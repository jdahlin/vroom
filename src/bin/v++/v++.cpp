/*
 * v++.cpp: vcc and v++, the drop-ins for clang and clang++.
 *
 * Purpose: one command, begun and ended by this process (program.h).  Its name
 * says which of the two it is: with "++" in it a C source is C++.
 * Boundary: the process alone: its stack, its words, its streams.
 *
 *   v++ --batch JOBS [-j N] [-C DIR] [--cmp] [--batch-err]
 *       for tests of what compiles share: many commands in this one (batch.h)
 */
#include <string_view>

#include "batch.h"
#include "port/resources.h"
#include "../driver/process-line.h"
#include "program.h"

#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
int hack_main(int, char **, int (*)(int, char **));
static int real_main(int count, char **arguments);
int main(int c, char **a)
{
    int r = hack_main(c, a, real_main);
    fflush(stderr);
    while (wait(nullptr) > 0)
        ;
    return r;
}
static int real_main(int count, char **arguments)
{
    /* (a deep expression nests as deep in the compiler) */
    port::stack_limit_raise(16u << 20);
    port::standard_streams_reserve();
    driver::ProcessLine process;
    driver::process_line_read(count, arguments, process);
    if (process.words.size() > 2 && process.words[1] == "--batch")
        return vxx::batch_run(process.line);
    return vxx::program_run(process.line, {.process_ends = true});
}

