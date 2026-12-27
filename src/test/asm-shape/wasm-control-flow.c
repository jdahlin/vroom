/* Structured control flow on WebAssembly (arch/wasm/vir/control-flow.cpp).
 * A reducible function has no dispatch: a loop is one `loop`, whose exit comes
 * after its end, two loops in a row do not nest, a switch of dense cases is a
 * br_table and one of a few far apart is comparisons.  A loop with two entries
 * goes through the dispatch.
 *
 * TARGET: wasm32-unknown-emscripten
 * LEVEL: -O1
 * FLAGS: -fno-vectorize -fno-unroll-loops
 * MATCH: sum: (.*\n)*?\tloop\n(.*\n)*?\tbr\t0\n\tend_loop\n
 * NO-TEXT: sum: br_table
 * MATCH: two: (.*\n)*?\tloop\n(.*\n)*?\tend_loop\n(.*\n)*?\tloop\n(.*\n)*?\tend_loop\n
 * NO-MATCH: two: \tend_loop\n(\tend_block\n)*\tend_loop\n
 * NO-TEXT: two: br_table
 * TEXT: dense: br_table
 * WITHOUT: dense: loop
 * NO-TEXT: sparse: br_table
 * MATCH: entries: (.*\n)*?\tloop\n(.*\n)*?\tbr_table
 */
int g(int);
int sum(const int *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s ^= g(p[i]);
    return s;
}
void two(int n)
{
    for (int i = 0; i < n; i++)
        g(i);
    for (int i = 0; i < n; i++)
        g(-i);
}
int dense(int x)
{
    switch (x) {
    case 1: return g(11);
    case 2: return g(3);
    case 3: return g(8);
    case 4: return g(1);
    case 6: return g(30);
    default: return g(0);
    }
}
int sparse(int x)
{
    switch (x) {
    case 1: return g(11);
    case 1000: return g(3);
    case 200000: return g(8);
    default: return g(0);
    }
}
void entries(int n)
{
    if (g(1))
        goto inside;
    do {
        g(2);
    inside:
        g(3);
    } while (g(4));
}
