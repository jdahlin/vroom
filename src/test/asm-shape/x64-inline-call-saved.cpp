/* A callee is weighed without the call and the arguments its copy saves, its minimums as one
 * instruction each and an index's constant as nothing, as LLVM does.
 *
 * Why: Skia's anti-aliased path fill calls blit_two_alphas for each row's edge; clang copies it
 * into its two callers.  `large`, twice the size, stays a call.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-TEXT: rows: two_alphas
 * TEXT: rows_large: large
 */
struct Blitter {
    virtual Blitter *real(bool force = false);
    virtual void anti_h(int x, int y, unsigned char alpha);
    virtual void anti_h2(int x, int y, unsigned a, unsigned b);
};

static void add(unsigned char *alpha, unsigned char delta)
{
    int sum = *alpha + delta;
    *alpha = sum < 255 ? sum : 255;
}

static void two_alphas(Blitter *b, int y, int x, unsigned char a1, unsigned char a2,
                       unsigned char full, unsigned char *row, bool no_real)
{
    if (row) {
        add(&row[x], a1);
        add(&row[x + 1], a2);
    } else if (full == 0xff && !no_real) {
        b->real()->anti_h2(x, y, a1, a2);
    } else {
        b->anti_h(x, y, a1);
        b->anti_h(x + 1, y, a2);
    }
}

static void large(Blitter *b, int y, int x, unsigned char a1, unsigned char a2,
                  unsigned char full, unsigned char *row, bool no_real)
{
    if (row) {
        add(&row[x], a1);
        add(&row[x + 1], a2);
        add(&row[x + 2], a1 ^ a2);
        add(&row[x + 3], a1 & a2);
    } else if (full == 0xff && !no_real) {
        b->real()->anti_h2(x, y, a1, a2);
        b->real()->anti_h2(x + 2, y, a2, a1);
    } else {
        b->anti_h(x, y, a1);
        b->anti_h(x + 1, y, a2);
        b->anti_h(x + 2, y, a1 ^ a2);
        b->anti_h(x + 3, y, a1 & a2);
    }
}

extern "C" void rows(Blitter *b, int y, int x, int k, unsigned char *row)
{
    two_alphas(b, y, x, k, k >> 8, 0xff, row, false);
    two_alphas(b, y + 1, x + k, k >> 3, k >> 9, k >> 4, row, true);
}

extern "C" void rows_large(Blitter *b, int y, int x, int k, unsigned char *row)
{
    large(b, y, x, k, k >> 8, 0xff, row, false);
    large(b, y + 1, x + k, k >> 3, k >> 9, k >> 4, row, true);
}
