/* A constant that an operation writes its result over is made in the result's register: no second register keeps it for an
 * instruction that takes it as an immediate, nor for another path, where making it again costs as much as the copy.
 *
 * Why: `(1 << n) - 1`, the mask of every hash table, had a copy of the 1 (the sizes of CPython's dictionaries; 4% of the
 * instructions of zlib's decompression).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * MATCH: mask: movl\t\$1, %eax
 * NO-MATCH: mask: movq\t%rdx|movq\t%rax|subq\t%r
 * MATCH: bit: movl\t\$1, %eax
 * NO-MATCH: bit: movq\t%rdx
 * NO-MATCH: other_path: movq\t%r[^,]*, %r(?!cx)
 */
void use(unsigned long, unsigned long);
unsigned long mask(int n) { return (1ul << n) - 1; }
unsigned long bit(int n) { return 1ul << n; }
unsigned long other_path(unsigned long n, unsigned long *out)
{
    unsigned long b = 1ul << n;
    if (*out & b)
        *out = b * 3;
    else
        out[1ul << *out] = b;
    return 0;
}
