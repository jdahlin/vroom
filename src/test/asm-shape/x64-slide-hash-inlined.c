/* zlib's slide_hash, inlined into its caller as in deflate's fill_window: 8 entries at a time.
 *
 * Why: a function that is inlined somewhere reaches the vectorizer with the loop's two blocks merged into one, and
 * a loop of one block was not looked at: 485 million of deflate -6's 5.7 billion instructions, clang's 30.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * WITH: slide_hash: ^psubusw$
 * WITH: fill_window: ^psubusw$
 */
typedef unsigned short Pos;
struct state {
    unsigned w_size, hash_size;
    Pos *prev, *head;
    int slid;
};
static void slide_hash(struct state *s)
{
    unsigned n, m;
    Pos *p;
    unsigned wsize = s->w_size;

    n = s->hash_size;
    p = &s->head[n];
    do {
        m = *--p;
        *p = (Pos)(m >= wsize ? m - wsize : 0);
    } while (--n);
    n = wsize;
    p = &s->prev[n];
    do {
        m = *--p;
        *p = (Pos)(m >= wsize ? m - wsize : 0);
    } while (--n);
    s->slid = 1;
}
void fill_window(struct state *s, unsigned more)
{
    if (more > s->w_size)
        slide_hash(s);
}
void (*keep)(struct state *) = slide_hash;
