/* 65,536 designated elements, each of which leaves a member out: the analysis
 * looked for the list's closing brace once for each, 1,044 G instructions. */
struct Pair {
    short a, b;
};
#define A(x)                                                                   \
    [__COUNTER__].b = x, [__COUNTER__].b = x, [__COUNTER__].b = x,             \
    [__COUNTER__].b = x,
#define B(x) A(x) A(x) A(x) A(x)
#define C(x) B(x) B(x) B(x) B(x)
#define D(x) C(x) C(x) C(x) C(x)
#define E(x) D(x) D(x) D(x) D(x)
#define F(x) E(x) E(x) E(x) E(x)
#define G(x) F(x) F(x) F(x) F(x)
#define H(x) G(x) G(x) G(x) G(x)
static Pair pairs[] = {H(3)};

int main()
{
    unsigned long a = 0, b = 0;
    for (const Pair &p : pairs) {
        a += (unsigned long)p.a;
        b += (unsigned long)p.b;
    }
    if (sizeof pairs / sizeof pairs[0] != 65536)
        return 1;
    return a != 0 || b != 3 * 65536;
}
