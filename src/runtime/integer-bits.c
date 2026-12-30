/*
 * The number of one bits, libgcc's "Integer library routines":
 *
 *   __popcountdi2 (unsigned long)  __popcountti2 (unsigned __int128)
 *
 * What a compiler calls for a processor without the instruction; glibc's own
 * libc.a does.  Sums of neighbours: pairs of bits, then of pairs, then the
 * bytes by a multiplication, whose top byte is their sum.
 */
#include "runtime-internal.h"

static int ones(vccrt_u64 x)
{
    x -= x >> 1 & 0x5555555555555555u;
    x = (x & 0x3333333333333333u) + (x >> 2 & 0x3333333333333333u);
    x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0fu;
    return (int)(x * 0x0101010101010101u >> 56);
}

int __popcountdi2(vccrt_u64 x)
{
    return ones(x);
}

int __popcountti2(vccrt_u128 x)
{
    vccrt_words w = {.all = x};
    return ones(w.half.low) + ones(w.half.high);
}
