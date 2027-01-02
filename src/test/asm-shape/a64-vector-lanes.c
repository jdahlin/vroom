/* A lane of a vector is read and written in registers: integers went through the stack, which x86-64 still does
 * (a shuffle and a move there).  A lane put in every lane is one dup, however it is written.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2
 * NO-MATCH: word: sp
 * NO-MATCH: word_put: sp
 * NO-MATCH: long_lane: sp
 * NO-MATCH: byte: sp
 * NO-MATCH: short_signed: sp
 * MATCH: repeated: :\n\t\.inst\t0x4e1c0400\n(\.LBB\w+:\n)?\tret
 * MATCH: splat: :\n\t\.inst\t0x4e1c0400\n(\.LBB\w+:\n)?\tret
 */
typedef unsigned words __attribute__((vector_size(16)));
typedef long long longs __attribute__((vector_size(16)));
typedef unsigned char bytes __attribute__((vector_size(16)));
typedef short shorts __attribute__((vector_size(16)));
unsigned word(words a) { return a[3]; }
words word_put(words a, unsigned x) { a[2] = x; return a; }
long long long_lane(longs a) { return a[1]; }
unsigned char byte(bytes a) { return a[9]; }
int short_signed(shorts a) { return a[5]; }
words repeated(words a)
{
    words r = {0};
    r[0] = a[3];
    r[1] = a[3];
    r[2] = a[3];
    r[3] = a[3];
    return r;
}
words splat(words a) { return (words){a[3], a[3], a[3], a[3]}; }
