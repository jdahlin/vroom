// What a loop may assume of the memory it writes: a pointer the function was given is none into
// its own frame, and the result's memory is reached through nothing else until its address is
// handed out.  The callers here pass every address that could prove it wrong.
extern "C" int printf(const char *, ...);

struct Table {
    long total;
    long values[6];
};

long *kept;
__attribute__((noinline)) void keep(long *p) { kept = p; }

// the limit's address is out, and *p may be it only when p came from there
__attribute__((noinline)) long through_kept(long *unrelated, long n)
{
    long limit = n;
    keep(&limit);
    long *p = kept, rounds = 0;
    for (long i = 0; i < limit; i++) {
        *p = 3; // (is limit)
        *unrelated = i;
        rounds++;
    }
    return rounds;
}

// ... and never when it is a parameter
__attribute__((noinline)) long through_parameter(long *p, long n)
{
    long limit = n;
    keep(&limit);
    long rounds = 0;
    for (long i = 0; i < limit; i++) {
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
__attribute__((noinline)) Table counted(long n)
{
    Table made = {};
    keep(&made.total);
    long *p = kept;
    for (long i = 0; i < n; i++) {
        made.total += 1;
        *p += 10;
    }
    return made;
}

// a slot written through a pointer to one of two
__attribute__((noinline)) long either(bool first, long n)
{
    long a = n, b = n;
    keep(&a);
    keep(&b);
    long *p = &b;
    if (first)
        p = &a;
    long rounds = 0;
    for (long i = 0; i < a; i++) {
        *p = 2;
        rounds++;
    }
    return rounds;
}

// a slot's own elements, by an index from outside
__attribute__((noinline)) long elements(long n, long at)
{
    long bounds[4] = {n, n, n, n};
    keep(bounds);
    long rounds = 0;
    for (long i = 0; i < bounds[1]; i++) {
        bounds[at] = 4;
        rounds++;
    }
    return rounds;
}

int main()
{
    long other = 0;
    printf("%ld %ld\n", through_kept(&other, 9), other);
    printf("%ld %ld\n", through_parameter(&other, 9), other);
    Table t = {7, {1, 2, 3, 4, 5, 6}};
    t = sums(&t);
    printf("%ld %ld %ld\n", t.total, t.values[0], t.values[5]);
    t = counted(5);
    printf("%ld\n", t.total);
    printf("%ld %ld\n", either(true, 8), either(false, 8));
    printf("%ld %ld\n", elements(9, 1), elements(9, 2));
}
