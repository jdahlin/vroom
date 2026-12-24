// What a loop may assume of the memory it writes: a pointer the function was given is none into
// its own frame, and the result's memory is reached through nothing else until its address is
// handed out.  The callers here pass every address that could prove it wrong.
extern "C" int printf(const char *, ...);
using int64 = long long; // (long has 32 bits on Windows)

struct Table {
    int64 total;
    int64 values[6];
};

int64 *kept;
__attribute__((noinline)) void keep(int64 *p) { kept = p; }

// the limit's address is out, and *p may be it only when p came from there
__attribute__((noinline)) int64 through_kept(int64 *unrelated, int64 n)
{
    int64 limit = n;
    keep(&limit);
    int64 *p = kept, rounds = 0;
    for (int64 i = 0; i < limit; i++) {
        *p = 3; // (is limit)
        *unrelated = i;
        rounds++;
    }
    return rounds;
}

// ... and never when it is a parameter
__attribute__((noinline)) int64 through_parameter(int64 *p, int64 n)
{
    int64 limit = n;
    keep(&limit);
    int64 rounds = 0;
    for (int64 i = 0; i < limit; i++) {
        *p = 3;
        rounds++;
    }
    return rounds;
}

// the result is made from an object that it may replace
__attribute__((noinline)) Table sums(const Table *from)
{
    Table made = {};
    for (int i = 0; i < 6; i++) {
        made.total += from->values[i] * 1099511628211;
        made.values[i] = from->values[5 - i] + from->total;
    }
    return made;
}

// the result's address goes out before the loop
__attribute__((noinline)) Table counted(int64 n)
{
    Table made = {};
    keep(&made.total);
    int64 *p = kept;
    for (int64 i = 0; i < n; i++) {
        made.total += 1;
        *p += 10;
    }
    return made;
}

// a slot written through a pointer to one of two
__attribute__((noinline)) int64 either(bool first, int64 n)
{
    int64 a = n, b = n;
    keep(&a);
    keep(&b);
    int64 *p = &b;
    if (first)
        p = &a;
    int64 rounds = 0;
    for (int64 i = 0; i < a; i++) {
        *p = 2;
        rounds++;
    }
    return rounds;
}

// a slot's own elements, by an index from outside
__attribute__((noinline)) int64 elements(int64 n, int64 at)
{
    int64 bounds[4] = {n, n, n, n};
    keep(bounds);
    int64 rounds = 0;
    for (int64 i = 0; i < bounds[1]; i++) {
        bounds[at] = 4;
        rounds++;
    }
    return rounds;
}

int main()
{
    int64 other = 0;
    printf("%lld %lld\n", through_kept(&other, 9), other);
    printf("%lld %lld\n", through_parameter(&other, 9), other);
    Table t = {7, {1, 2, 3, 4, 5, 6}};
    t = sums(&t);
    printf("%lld %lld %lld\n", t.total, t.values[0], t.values[5]);
    t = counted(5);
    printf("%lld\n", t.total);
    printf("%lld %lld\n", either(true, 8), either(false, 8));
    printf("%lld %lld\n", elements(9, 1), elements(9, 2));
}
