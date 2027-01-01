/* Small classes whose fields a loop works on: zeroed in one store and then counted in one by one (slot-promotion), pushed onto a
   vector from a temporary (slot-forwarding), numbers tested for evenness (simplify), and calls that add more than one
   thing to their own result (tail-recursion).  The values are what the optimizers must keep. */
extern "C" int printf(const char *, ...);
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);

using uint64_t = unsigned long long;

/* as std::vector is: the temporary's address goes to the function that makes it larger */
template <typename T> struct Stack {
    T *first = nullptr, *last = nullptr, *room = nullptr;
    ~Stack()
    {
        free(first);
    }
    __attribute__((noinline)) void grow(const T &value)
    {
        const long n = last - first, more = n ? 2 * n : 1;
        T *to = static_cast<T *>(malloc(static_cast<__SIZE_TYPE__>(more) * sizeof(T)));
        for (long i = 0; i < n; i++)
            to[i] = first[i];
        to[n] = value;
        free(first);
        first = to, last = to + n + 1, room = to + more;
    }
    void push_back(T &&value)
    {
        if (last == room) {
            grow(value);
            return;
        }
        __builtin_memcpy(last, &value, sizeof(T));
        last++;
    }
    bool empty() const
    {
        return first == last;
    }
};

struct Pair {
    int step = 0, sum = 0;
    bool odd = false;
    bool next(int &out)
    {
        step += 1;
        if (step % 2 == 0) {
            sum += step;
            odd = !odd;
        }
        out = odd ? sum : -sum;
        return step < 1000;
    }
};

/* numbers paired up, with a flag for the first of each (loop-states) */
__attribute__((noinline)) int pairs_run(int limit)
{
    int kept = 0, pairs = 0;
    bool has = false;
    for (int i = 1;; i++) {
        if (i % 3 == 0)
            continue;
        if (has) {
            has = false;
            if (++pairs == limit)
                return kept * 1000 + i;
        } else {
            has = true;
            kept = i;
        }
    }
}
/* the same, the flag inverted each time */
__attribute__((noinline)) int pairs_sum(const int *from)
{
    int sum = 0, kept = 0;
    bool has = false;
    for (;; from++) {
        if (*from < 0)
            continue;
        if (has) {
            sum += kept * *from;
            if (sum > 1000)
                return sum;
        } else {
            kept = *from;
        }
        has = !has;
    }
}
/* words in a text, and the characters between quotes: both numbers of the flag have a way out */
__attribute__((noinline)) int quoted(const char *text)
{
    bool inside = false;
    int count = 0;
    for (; *text; text++) {
        if (*text == '"')
            inside = !inside;
        else if (inside)
            count++;
    }
    return count * 2 + inside;
}

struct Frame {
    int disk, from;
    short to;
    char via, phase;
    float weight;
};

__attribute__((noinline)) int pair_run()
{
    Pair p;
    int v = 0;
    unsigned mixed = 0;
    while (p.next(v))
        mixed = mixed * 3 + static_cast<unsigned>(v);
    return static_cast<int>(mixed);
}

__attribute__((noinline)) uint64_t frames_run(int n)
{
    Stack<Frame> stack;
    stack.push_back(Frame{n, 1, 2, 3, 0, 0.5f});
    uint64_t hash = 0;
    while (!stack.empty()) {
        Frame f = stack.last[-1];
        stack.last--;
        hash = hash * 31 + static_cast<uint64_t>(f.from * 100 + f.to * 10 + f.via) +
               static_cast<uint64_t>(f.weight * 2);
        if (!f.disk)
            continue;
        if (!f.phase) {
            stack.push_back(Frame{f.disk, f.from, f.to, f.via, 1, f.weight + 1});
            stack.push_back(Frame{f.disk - 1, f.via, static_cast<short>(f.from), static_cast<char>(f.to), 0, f.weight});
        } else {
            stack.push_back(Frame{f.disk - 1, f.to, static_cast<short>(f.via), static_cast<char>(f.from), 0, f.weight});
        }
    }
    return hash;
}

__attribute__((noinline)) int multiples(int x)
{
    return (x % 2 == 0) + 2 * (x % 8 != 0) + 4 * (x % 1024 == 0);
}
__attribute__((noinline)) int multiples(long long x)
{
    return (x % 2 == 0) + 2 * (x % 4 != 0) + 4 * (x % (1ll << 40) == 0);
}

__attribute__((noinline)) uint64_t hanoi(int disk, int from, int to, int via)
{
    if (!disk)
        return 0;
    return hanoi(disk - 1, from, via, to) + hanoi(disk - 1, via, to, from) + 1ull;
}
__attribute__((noinline)) unsigned steps(unsigned n)
{
    if (n < 3)
        return n + 5;
    return n % 3 + (steps(n - 1) + n * 7) + steps(n / 3);
}

int main()
{
    printf("%d\n%llu\n", pair_run(), static_cast<unsigned long long>(frames_run(9)));
    const int ints[] = {0, 1, -1, 2, -2, 7, -8, 1024, -2147483647 - 1, 2147483647};
    for (int x : ints)
        printf("%d", multiples(x));
    printf("\n");
    const long long longs[] = {0ll, -1ll, -2ll, 4ll, -4ll, 1ll << 40, -(1ll << 40), (1ll << 40) + 2, -9223372036854775807ll - 1};
    for (long long x : longs)
        printf("%d", multiples(x));
    const int numbers[] = {3, -1, 4, -5, -6, 7, 8, 2, 9, -1, 30, 40};
    printf("\n%d", pairs_sum(numbers));
    printf("\n%d %d %d %d", pairs_run(1), pairs_run(100), quoted("a \"bc\" d \"efg"), quoted(""));
    printf("\n%llu %u\n", static_cast<unsigned long long>(hanoi(12, 0, 1, 2)), steps(200));
}
