/* An array walked by an int up to a count from outside the loop: one byte offset, compared with the
 * count times the size.
 *
 * Why: only a constant bound was taken, so each round widened the index, multiplied it and added
 * the base, for each array; and the pointers that the source advances were advanced although nothing
 * read them any more.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: scale: movups\t\(%rsi,(%r\w+),1\)(?:[^\n]*\n)*?\tmovups\t%xmm\d+, \(%rdi,\1,1\)\n
 * MATCH: scale: leaq	32\((%r[a-z0-9]+)\), \1\n
 * NO-MATCH: scale: leaq	[^\n]*\n(?:[^\n]*\n)*?	leaq	
 * WITHOUT: field: cltq
 * MATCH: field: leaq	4\((%r[a-z0-9]+)\), \1\n
 */
typedef float V __attribute__((vector_size(16), aligned(4)));
struct S {
    int n;
    float k;
};
extern "C" {
void scale(float *to, const float *from, int count, V s)
{
    for (int i = 0; i < count; ++i) {
        *(V *)to = *(const V *)from * s;
        *(V *)(to + 4) = *(const V *)(from + 4) * s;
        from += 8;
        to += 8;
    }
}
float field(const S *s, const float *a)
{
    float t = 0;
    for (int i = 0; i < s->n; i++)
        t += a[i] * s->k;
    return t;
}
}
