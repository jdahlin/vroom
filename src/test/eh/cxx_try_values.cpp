//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// Values across invokes (doc/PLAN-vir-eh.md): a local written between calls in a try body and read in the
// handler (it stays in memory: a landing pad takes no block parameters), an invoke whose normal successor
// takes block parameters (a loop around the call: the edge gets its own block), a two-register result
// from a call that may throw, an empty class passed by value to a template.
extern "C" int printf(const char *, ...);
struct Pair { long a, b; };
static int step;
__attribute__((noinline)) static Pair two(int k)
{
    if (k == step)
        throw k;
    return Pair{k, 2L * k};
}
__attribute__((noinline)) static int one(int k)
{
    if (k == step)
        throw k + 100;
    return k;
}
static long run(int at)
{
    long progress = 0, sum = 0;
    step = at;
    try {
        for (int i = 0; i < 6; i++) {
            Pair p = two(i);
            progress = i;
            sum += p.a + p.b + one(i + 10);
            progress = 10 * i;
        }
    } catch (int e) {
        return 1000 * e + progress * 7 + sum;
    }
    return sum;
}
template <class F> static long call(F f) { return f(); }
int main()
{
    long h = 0;
    for (int at = -1; at < 20; at++)
        h = h * 31 + run(at) + call([] { return 3L; });
    printf("%ld\n", h);
    return !(h == -2001280257671683912L); /* clang++'s */
}
