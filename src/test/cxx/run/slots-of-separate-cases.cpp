// Variables whose addresses escape share the frame only where no use of one reaches a use of another:
// an address kept while the function goes on is of a variable nothing else is stored over.
#include <stdio.h>
struct Block { int words[16]; };
static Block *kept[4];
static int kept_count;
__attribute__((noinline)) static void fill(Block &b, int seed)
{
    for (int k = 0; k < 16; k++)
        b.words[k] = seed + k;
}
__attribute__((noinline)) static void keep(Block &b) { kept[kept_count++] = &b; }
__attribute__((noinline)) static int sum()
{
    int total = 0;
    for (int i = 0; i < kept_count; i++)
        for (int k = 0; k < 16; k++)
            total += kept[i]->words[k];
    return total;
}
// the cases meet again behind the switch, where the one that was taken is still in use
__attribute__((noinline)) static int joined(int kind, int more)
{
    Block a, b, c;
    kept_count = 0;
    switch (kind) {
    case 0: fill(a, 1); keep(a); break;
    case 1: fill(b, 100); keep(b); break;
    default: fill(c, 1000); keep(c); break;
    }
    Block d;
    fill(d, more);
    keep(d);
    return sum();
}
// a round uses what the round before filled
__attribute__((noinline)) static int rounds(int count)
{
    Block a, b;
    kept_count = 0;
    fill(a, 0);
    int total = 0;
    for (int k = 0; k < count; k++) {
        if (k & 1) {
            for (int w : b.words)
                total += w;
            fill(a, k);
        } else {
            fill(b, k * 10);
            for (int w : a.words)
                total += w;
        }
    }
    return total;
}
// one escapes, the other's address does not; both are live at the call
__attribute__((noinline)) static int beside(int seed)
{
    Block a, b;
    kept_count = 0;
    for (int k = 0; k < 16; k++)
        b.words[k] = seed * k;
    fill(a, seed);
    keep(a);
    int total = sum();
    for (int w : b.words)
        total += w;
    return total;
}
// each case with a deeper call's variables, as an inlined dispatcher
static inline int deeper(int seed)
{
    Block x, y;
    fill(x, seed);
    fill(y, seed + 1);
    int total = 0;
    for (int k = 0; k < 16; k++)
        total += x.words[k] * y.words[15 - k];
    return total;
}
__attribute__((noinline)) static int dispatch(int kind, int depth)
{
    if (kind == 0) {
        Block a;
        fill(a, depth);
        int below = depth ? dispatch(1, depth - 1) : 0;
        return below + a.words[3] + deeper(depth);
    }
    Block b;
    fill(b, -depth);
    int here = deeper(depth + 7);
    return here + b.words[5] + (depth ? dispatch(0, depth - 1) : 0);
}
int main()
{
    printf("%d %d %d\n", joined(0, 5), joined(1, 5), joined(2, 5));
    printf("%d %d\n", rounds(1), rounds(6));
    printf("%d\n", beside(3));
    printf("%d %d\n", dispatch(0, 5), dispatch(1, 4));
}
