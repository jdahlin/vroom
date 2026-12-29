/* The count of a loop's shifts is in %rcx for the whole loop, also where it arrives in another
 * register or a loop variable would take %rcx.
 *
 * Why: a value that lives on was copied to %rcx in front of every shift, since the allocator keeps
 * values out of registers that the loop needs, and did not ask whether it was this value that
 * needed it (simdcomp's driver: two copies in 15 instructions).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -fno-vectorize
 * NO-TEXT: made: %rcx(.|\n)*mov[lq]\t%[a-z0-9]+, %[re]cx(.|\n)*mov[lq]\t%[a-z0-9]+, %[re]cx
 * NO-TEXT: arrives: shrl(.|\n)*mov[lq]\t%[a-z0-9]+, %[re]cx(.|\n)*shll
 * two counts take turns
 * TEXT: two: shrl(.|\n)*mov[lq]\t%[a-z0-9]+, %[re]cx\n(.|\n)*shll
 */
unsigned made(unsigned *in, unsigned bits, unsigned seed)
{
    for (int i = 0; i < 128; i++) {
        seed = seed * 1103515245u + 12345u;
        in[i] = seed >> (32 - bits);
    }
    return seed;
}
unsigned arrives(const unsigned *p, unsigned *q, unsigned n)
{
    unsigned s = 0;
    for (long i = 0; i < 1000; i++) {
        q[i] = p[i] >> n;
        s ^= p[i] << n;
    }
    return s;
}
unsigned two(const unsigned *p, unsigned *q, unsigned n, unsigned m)
{
    unsigned s = 0;
    for (long i = 0; i < 1000; i++) {
        q[i] = p[i] >> n;
        s ^= p[i] << m;
    }
    return s;
}
