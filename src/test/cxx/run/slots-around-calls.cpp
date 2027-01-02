/* cxx-run-flags: -fexceptions */
// A variable whose address only seldom made calls have is a copy of its own between them: what a call writes is
// read behind it, also where the function itself only writes that part, and a landing pad sees what the call left.
extern "C" int printf(const char *, ...);
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);

struct Stack {
    int *begin, *end, *room;
};

__attribute__((noinline)) static void grow(Stack &s, const int &value)
{
    const long count = s.end - s.begin, room = count ? 2 * count : 1;
    int *made = static_cast<int *>(malloc(room * sizeof(int)));
    made[count] = value;
    for (long k = 0; k < count; k++)
        made[k] = s.begin[k];
    free(s.begin);
    s = {made, made + count + 1, made + room};
}

static inline void push(Stack &s, int value)
{
    if (s.end == s.room)
        grow(s, value);
    else
        *s.end++ = value;
}

__attribute__((noinline)) static long stack_sum(int n)
{
    Stack s = {nullptr, nullptr, nullptr};
    long sum = 0;
    for (int k = 0; k < n; k++) {
        push(s, k);
        push(s, k + 1);
        sum += *--s.end;
    }
    while (s.begin != s.end)
        sum += 3 * *--s.end;
    free(s.begin);
    return sum;
}

struct Pair {
    int seen, hidden;
};

__attribute__((noinline)) static void pair_set(Pair &p, int v)
{
    p.seen += v;
    p.hidden = 7 * v;
}

__attribute__((noinline)) static int pair_get(const Pair &p)
{
    return p.hidden;
}

// (the function never reads `hidden`)
__attribute__((noinline)) static int hidden_kept(int n)
{
    Pair p = {0, 0};
    int sum = 0;
    for (int k = 0; k < n; k++) {
        p.seen += k;
        p.seen ^= 3;
        if (__builtin_expect(k % 50 == 49, 0)) {
            pair_set(p, k);
            sum += pair_get(p);
        }
        if (k == 20)
            p.hidden = 1;
    }
    return sum + p.seen;
}

__attribute__((noinline)) static void throws_at(Pair &p, int k)
{
    p.seen += 1000;
    p.hidden = k;
    if (k == 149)
        throw k;
}

__attribute__((noinline)) static void may_throw(int k)
{
    if (k == 1000)
        throw k;
}

__attribute__((noinline)) static int pad_reads(int n, int other)
{
    Pair p = {1, 2};
    try {
        for (int k = 0; k < n; k++) {
            p.seen += k;
            p.hidden ^= p.seen;
            if (__builtin_expect(k % 50 == 49, 0))
                throws_at(p, k);
            if (k == other)
                may_throw(1000);
        }
    } catch (int k) {
        return p.seen * 3 + p.hidden + k;
    }
    return p.seen + p.hidden;
}

static Pair *kept;
__attribute__((noinline)) static void keep(Pair &p)
{
    kept = &p;
}
__attribute__((noinline)) static void change_kept()
{
    if (kept)
        kept->seen += 5;
}

__attribute__((noinline)) static int address_kept(int n)
{
    Pair p = {1, 2};
    for (int k = 0; k < n; k++) {
        p.seen += k;
        p.hidden += p.seen;
        if (__builtin_expect(k == 3, 0))
            keep(p);
        change_kept();
    }
    kept = nullptr;
    return p.seen + p.hidden;
}

int main()
{
    printf("%ld %ld\n", stack_sum(5), stack_sum(1000));
    printf("%d\n", hidden_kept(160));
    printf("%d %d %d\n", pad_reads(40, -1), pad_reads(200, -1),
           pad_reads(200, 77));
    printf("%d\n", address_kept(10));
}
