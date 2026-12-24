/* Constants, or one value, stored side by side are one store, also when a class of single fields
 * only becomes that by inlining its constructors.
 *
 * Why: Skia's skvx::Vec<16, uint8_t> is made of its halves down to one number each, so a vector of
 * one value was sixteen stores of a byte, and the load of the vector waited for them all.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: ones: pcmpeqd
 * NO-MATCH: ones: movb|\(%rsp\)
 * MATCH: bytes: imull\s+\$16843009
 * MATCH: bytes: pshufd
 * NO-MATCH: bytes: movb|\(%rsp\)
 * MATCH: floats: shufps|pshufd
 * NO-MATCH: floats: movss|\(%rsp\)
 * MATCH: fields: movq\s+\$0, \(%rdi\)
 * NO-MATCH: fields: movl
 *
 * Another access between them: the stores stay apart.
 * MATCH: read_between: movl\s+\$0, \(%rdi\)
 * MATCH: read_between: movl\s+\$0, 4\(%rdi\)
 */
template <int N, typename T> struct Vec {
    Vec<N / 2, T> lo, hi;
    Vec(T x) : lo(x), hi(x)
    {
    }
};
template <typename T> struct Vec<1, T> {
    T val;
    Vec(T x) : val(x)
    {
    }
};
struct Pair {
    int a, b;
};
extern "C" {
void ones(Vec<16, unsigned char> *p)
{
    *p = Vec<16, unsigned char>(255);
}
void bytes(Vec<16, unsigned char> *p, unsigned char c)
{
    *p = Vec<16, unsigned char>(c);
}
void floats(Vec<4, float> *p, float x)
{
    *p = Vec<4, float>(x);
}
void fields(Pair *p)
{
    p->a = 0;
    p->b = 0;
}
int read_between(Pair *p, int *q)
{
    p->a = 0;
    int k = *q;
    p->b = 0;
    return k;
}
}
