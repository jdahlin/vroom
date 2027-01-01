/*
 * in-process.h: v++ in the process of a test.
 *
 * Purpose: one command, in the directory, with the environment and on the
 * descriptors of a test, by the code that v++ itself runs (program.h).  Threads: any number at a time.
 */
#ifndef VCC_BIN_VXX_IN_PROCESS_H
#define VCC_BIN_VXX_IN_PROCESS_H

namespace vroom
{
struct HeaderBoundary;
} // namespace vroom

namespace vxx
{

struct TestPlace {
    const char *directory = nullptr; /* null: the process's */
    int output = 1, error = 2;
    char **environment = nullptr; /* up to a null; null: the process's */
    /* a session of its own: for a test that changes headers or a sysroot from
       one command to the next.  Else all commands share one */
    bool is_alone = false;
    vroom::HeaderBoundary *boundary = nullptr; /* Runner::boundary */
};

/* `arguments[0]` names the program: a .c file is C to vcc, C++ to v++.  The exit
   status */
int words_run(int count, const char *const *arguments, const TestPlace &place);

} // namespace vxx
#endif
