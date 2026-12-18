/*
 * The floating-point state of the process a test image runs in.
 *
 * `vtest run` maps an ELF image into its own process and calls it there, one test after the other, with no exec
 * (vtest.cpp "run").  exec is what gives a program the x87 stack, control word and MXCSR the ABI promises at
 * entry; here nothing does, so a test that leaves a value on the x87 stack, a changed rounding mode or a mask
 * bit behind would hand it to the next test of its shard, and which tests share a shard depends on -j.  The
 * fix is `reset` before each test; `read` and `print` say what a test inherited and what it left, and
 * `incident_*` describe a test that died of a signal (the faulting address, registers and the x87 state).
 * x86-64 Linux only: elsewhere every function does nothing.
 */
#ifndef VTEST_FPU_STATE_H
#define VTEST_FPU_STATE_H

#include <array>

namespace vtest_fpu
{

struct State {
    bool valid = false;
    unsigned control = 0, status = 0, tag = 0,
             mxcsr = 0; /* tag: one bit a register that holds a value */
    std::array<std::array<unsigned char, 10>, 8> stack =
        {}; /* st0..st7, 80-bit extended */
};

State read();
/* not what exec leaves: values on the x87 stack, another control word, MXCSR's masks, rounding or DAZ/FTZ (sticky
   exception flags alone are harmless) */
bool dirty(const State &s);
/* the state exec leaves: fninit and the default MXCSR */
void reset();
/* one line plus the registers that hold a value, to fd */
void print(int fd, const char *test, const char *when, const State &s);

/* a signal handler (SA_SIGINFO) keeps what the kernel saved, `incident_print` writes it after the jump out */
void incident_save(int sig, const void *info,
                   const void *context); /* siginfo_t *, ucontext_t * */
void incident_print(int fd, const char *test);

} // namespace vtest_fpu

#endif
