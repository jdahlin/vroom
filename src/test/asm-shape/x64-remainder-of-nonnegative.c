/* A division by a constant of a value known to be nonnegative needs no correction for its sign,
 * and a loop keeps the multiplier in a register.
 *
 * Why: each round loaded the 64-bit multiplier again and added the sign bit (Shootout/random).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * (an unrolled loop has one that loads it for the rounds left over)
 * FLAGS: -fno-unroll-loops
 * NO-TEXT: nonnegative: shrq\t\$63
 * TEXT: loop: movabsq(.|\n)*imulq\t\$3877
 * NO-TEXT: loop: movabsq(.|\n)*movabsq
 * the value that leaves the loop too is in the register the next round reads
 * WITHOUT: loop: jmp
 */
long nonnegative(unsigned x)
{
    return (long)x / 139968;
}
long loop(long x, long n)
{
    do
        x = (x * 3877 + 29573) % 139968;
    while (--n);
    return x;
}
