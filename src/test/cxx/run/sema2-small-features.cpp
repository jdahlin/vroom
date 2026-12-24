/* cxx-run-flags: -std=c++20 -fsema2 */
/* thread_local structured bindings, constrained non-generic lambdas, named
   literal operators, compound literal arrays, overflow into bool, and
   template arguments that designate members of unions */
extern "C" int printf(const char *, ...);

struct Pair { int a, b; };
thread_local auto [x, y] = Pair{1, 2};
int counted()
{
    thread_local auto [n, m] = Pair{0, 5};
    return ++n + m;
}

template <bool a> auto constrained()
{
    return []() requires a { return 7; };
}
template <class F> constexpr bool callable = requires(F f) { f(); };
static_assert(callable<decltype(constrained<true>())>);
static_assert(!callable<decltype(constrained<false>())>);

long double operator""_twice(long double v) { return v * 2; }
int operator""_length(const char *, decltype(sizeof 0) n) { return (int)n; }

int sum(const int *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

bool overflow(unsigned a, unsigned b, bool *out)
{
    return __builtin_add_overflow(a, b, out);
}
constexpr bool folded(unsigned a, unsigned b)
{
    bool r{};
    return __builtin_add_overflow(a, b, &r) == (a + b > 1) && r == ((a + b) & 1);
}
static_assert(folded(1, 1) && folded(1, 0) && folded(255, 2));

union U { int i; int j; long l; int arr[4]; } u;
template <int *P> int read() { return *P; }

int main()
{
    x += 10;
    printf("%d %d %d %d\n", x, y, counted(), counted());
    printf("%d\n", constrained<true>()());
    auto *twice = &operator""_twice;
    printf("%d %d\n", (int)twice(4), operator""_length("abc", 3));
    printf("%d\n", sum((int[]){1, 2, 3, 4}, 4));
    int total = 0;
    for (int i : (int[]){5, 6})
        total += i;
    printf("%d %d\n", total, (int)sizeof((int[]){1, 2, 3}));
    bool b = false;
    bool o = overflow(1, 1, &b);
    printf("%d %d\n", o, b);
    o = overflow(1, 0, &b);
    printf("%d %d\n", o, b);
    int one = 1;
    unsigned long most = ~0ul;
    o = __builtin_sub_overflow(one, 2, &b);
    printf("%d %d\n", o, b);
    o = __builtin_mul_overflow(most, most, &b);
    printf("%d %d\n", o, b);
    o = __builtin_mul_overflow(most, one, &b);
    printf("%d %d\n", o, b);
    o = __builtin_add_overflow((long)-one, most, &b);
    printf("%d %d\n", o, b);
    o = __builtin_add_overflow((long)-one, 2u, &b);
    printf("%d %d\n", o, b);
    u.arr[2] = 9;
    u.j = 4;
    printf("%d %d %d\n", read<&u.i>(), read<&u.j>(), read<&u.arr[2]>());
}
