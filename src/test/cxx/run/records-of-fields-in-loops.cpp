/* Small classes whose fields a loop works on: zeroed in one store and then counted in one by one (slot-promotion), pushed onto a
   vector from a temporary (slot-forwarding), numbers tested for evenness (simplify), and calls that add more than one
   thing to their own result (tail-recursion).  The values are what the optimizers must keep. */
#include <cstdint>
#include <cstdio>
#include <vector>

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
    std::vector<Frame> stack;
    stack.push_back(Frame{n, 1, 2, 3, 0, 0.5f});
    uint64_t hash = 0;
    while (!stack.empty()) {
        Frame f = stack.back();
        stack.pop_back();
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
    for (int x : {0, 1, -1, 2, -2, 7, -8, 1024, -2147483647 - 1, 2147483647})
        printf("%d", multiples(x));
    printf("\n");
    for (long long x : {0ll, -1ll, -2ll, 4ll, -4ll, 1ll << 40, -(1ll << 40), (1ll << 40) + 2, -9223372036854775807ll - 1})
        printf("%d", multiples(x));
    printf("\n%llu %u\n", static_cast<unsigned long long>(hanoi(12, 0, 1, 2)), steps(200));
}
