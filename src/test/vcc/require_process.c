/* vcc-require: program=process */
/* A program that must run in a process of its own: it changes process-wide state (MXCSR's rounding mode) that the
   other programs of a shard, which share one process, must not inherit.  Linked for the system's loader.  x86-64 only
   state; elsewhere it only prints. */
#include <stdio.h>

int main(void)
{
#if defined(__x86_64__)
    unsigned mxcsr = 0x1f80 | (2u << 13); /* round up */
    __asm__ volatile("ldmxcsr %0" : : "m"(mxcsr));
#endif
    printf("rounding upward\n");
    return 0;
}
