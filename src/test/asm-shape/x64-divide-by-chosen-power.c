/* A division by a number that is a power of two on every way to it is a shift by its zeros.
 *
 * Why: CPython's PyUnicode_New divides by the width of a character, 1, 2 or 4, for each string: an idiv.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: room: ^\ti?divq: 0
 * COUNT: room: ^\tshrq\t%cl: 1
 * COUNT: signed_room: ^\tidivq: 1
 * COUNT: sixes: ^\tidivq: 1
 */
long room(unsigned largest, long n)
{
    long width = largest < 256 ? 1L : largest < 65536 ? 2L : 4L;
    long header = largest < 128 ? 40L : 56L;
    return (0x7fffffffffffffffL - header) / width - n;
}
/* (rounds up where the dividend is negative) */
long signed_room(unsigned largest, long n)
{
    long width = largest < 256 ? 1L : largest < 65536 ? 2L : 4L;
    return n / width;
}
long sixes(unsigned largest)
{
    long width = largest < 256 ? 1L : largest < 65536 ? 2L : 6L;
    return (0x7fffffffffffffffL - 40) / width;
}
