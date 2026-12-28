// vectorize: how far bytes are from one that is the same each round, 16 at a time (x86-64's
// psadbw): the byte is spread over bytes, 0x101 times itself in lanes of 16 bits.  In lanes of its
// own every second byte of the sum was compared with 0.
// ROW: vectorize
// TARGETS: x64
// STAGE: vectorize
// CHECK: from_first: mul v\d+, 257
// CHECK: from_first: x86
// CHECK: first_from: mul v\d+, 257
// CHECK: first_from: x86
int from_first(const unsigned char *p, const unsigned char *k, long n)
{
    int s = 0;

    for (long i = 0; i < n; i++)
        s += __builtin_abs(p[i] - *k);
    return s;
}

int first_from(const unsigned char *p, const unsigned char *k, long n)
{
    int s = 0;

    for (long i = 0; i < n; i++)
        s += __builtin_abs(*k - p[i]);
    return s;
}
