// byte-loads: a number put together from bytes that are loaded side by side is one load, with a bswap
// when they are in the opposite order (MiBench's md5 had 11 instructions for each of its 16 words).
// ROW: byte-loads
// STAGE: byte-loads
// COUNT: little: = load: 1
// COUNT: little: = (or|add|shl): 0
// COUNT: big: = bswap: 1
// COUNT: big: = load: 1
// COUNT: sum: = load: 1
// an unrolled loop's too, of eight bytes
// COUNT: loop: = load.8: 1
// COUNT: loop: = load.1u: 0
// a store that may write one of the bytes is between the loads
// COUNT: written: = load.1u: 2
unsigned little(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24;
}
unsigned big(const unsigned char *p)
{
    return p[3] | p[2] << 8 | p[1] << 16 | (unsigned)p[0] << 24;
}
unsigned sum(const unsigned char *p)
{
    return p[0] + (p[1] << 8) + (p[2] << 16) + ((unsigned)p[3] << 24);
}
unsigned long long loop(const unsigned char *p)
{
    unsigned long long v = 0;
    for (int i = 0; i < 8; i++)
        v |= (unsigned long long)p[i] << 8 * i;
    return v;
}
unsigned written(const unsigned char *p, unsigned char *q)
{
    unsigned low = p[0];
    *q = 1;
    return low | p[1] << 8;
}
