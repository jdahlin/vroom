/* A loop's load and store have base and index in the instruction, and
 * nothing computes their addresses.  A loop that leaves for a copied epilogue (the asm statement's
 * function has one) branches back in one instruction: it was b.ge over b.
 *
 * TARGET: arm64-apple-darwin
 * LEVEL: -O2
 * MATCH: _vectors: \.inst\t0x3ce\w68\w+\n\t\.inst\t0x3ce\w68\w+\n\t\.inst\t0x4e\w+\n\t\.inst\t0x3ca\w68\w+\n
 * NO-TEXT: _vectors: \tadd\tx\d+, x[012], x
 * TEXT: _indexed: \tldr\tw\d+, \[x1, x\d+\]\n
 * TEXT: _indexed: \tstr\tw\d+, \[x0, x\d+\]\n
 * TEXT: _statement: \tb\.lt\t
 * NO-TEXT: _statement: \tb\t
 */
typedef unsigned char vector __attribute__((vector_size(16)));
void vectors(char *d, const char *s, const char *t, int n)
{
    for (int i = 0; i < n; i += 16)
        *(vector *)(d + i) = *(const vector *)(s + i) + *(const vector *)(t + i);
}
void indexed(int *d, const int *s, long n, long step)
{
    for (long i = 0; i < n; i += step)
        *(int *)((char *)d + i) = *(const int *)((const char *)s + i) / 3;
}
void statement(char *d, const char *s, int n)
{
    for (int i = 0; i < n; i += 16) {
        int r;
        __asm__("rbit %w0, %w1" : "=r"(r) : "r"(*(const int *)(s + i)));
        *(int *)(d + i) = r;
    }
}
