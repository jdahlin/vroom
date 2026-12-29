//% flags -std=c++20
/* [ext:gnu_vector_size]: vectors of long double, whose lanes are 16-byte
   objects: made, read, operated on, converted, passed and returned */
template <typename T, int N> using Vec
    __attribute__((ext_vector_type(N))) = T;
using One = long double __attribute__((vector_size(16)));
using Two = long double __attribute__((vector_size(32)));
using Four = long double __attribute__((vector_size(64)));
/* (integers as wide as a long double, which has 64 bits on macOS) */
using Mask = decltype(Two{} < Two{});
static_assert(sizeof(Mask{}[0]) == sizeof(long double));

struct Holder { int before; Two lanes; char after; };
struct Single { One lane; };

[[gnu::noinline]] One one(One x) { return x + 1.0L; }
[[gnu::noinline]] Two two(int, Two x, double y) { return x * (long double)y; }
[[gnu::noinline]] Four four(Four x) { return -x; }
[[gnu::noinline]] Holder holder(Holder x) { x.lanes[1] += x.before; return x; }
[[gnu::noinline]] Single single(Single x) { x.lane = x.lane / 4; return x; }
[[gnu::noinline]] long double lane(const Four &x, int i) { return x[i]; }
[[gnu::noinline]] void set(Four &x, int i, long double v) { x[i] = v; }

/* passed beside others, one of them destroyed by the function called */
union Mixed {
    Two vector;
    int word;
};
int destroyed = 0;
struct [[clang::trivial_abi]] Owner {
    int held;
    ~Owner() { destroyed += held; }
};
[[gnu::noinline]] int counted(Mixed x, int last, ...)
{
    __builtin_va_list list;
    __builtin_va_start(list, last);
    int first = __builtin_va_arg(list, int);
    __builtin_va_end(list);
    return first + last + (int)x.vector[1];
}
[[gnu::noinline]] int owned(Mixed x, Owner y) { return y.held + (int)x.vector[0]; }

Two global = {1.5L, -2.5L};
constexpr Two known = {3.0L, 4.0L};

int main()
{
    One a = {2.5L};
    if (one(a)[0] != 3.5L)
        return 1;
    Two b = two(1, global, 2.0);
    if (b[0] != 3.0L || b[1] != -5.0L)
        return 2;
    Four c = {1, 2, 3};
    c = four(c);
    if (lane(c, 0) != -1 || lane(c, 1) != -2 || lane(c, 2) != -3 || lane(c, 3) != 0)
        return 3;
    set(c, 1, 0x1.0000000000000002p0L);
    if (lane(c, 1) != 0x1.0000000000000002p0L || lane(c, 0) != -1 || lane(c, 2) != -3)
        return 4;
    Holder h = holder({5, {1, 2}, 'x'});
    if (h.lanes[0] != 1 || h.lanes[1] != 7 || h.after != 'x')
        return 5;
    if (single({{10}}).lane[0] != 2.5L)
        return 6;
    Mask less = b < known;
    Mask same = b == known;
    Mask none = !b;
    if (less[0] != 0 || less[1] != -1 || same[0] != -1 || same[1] != 0 || none[0] != 0)
        return 7;
    b += known;
    b = b - 1;
    if (b[0] != 5 || b[1] != -2)
        return 8;
    using D = Vec<double, 2>;
    using L = Vec<long double, 2>;
    using I = Vec<int, 2>;
    using W = Vec<__int128, 2>;
    L wide = __builtin_convertvector(D{0.5, -7.75}, L);
    I narrow = __builtin_convertvector(wide, I);
    W whole = __builtin_convertvector(wide, W);
    D back = __builtin_convertvector(wide * 2.0L, D);
    if (wide[1] != -7.75L || narrow[1] != -7 || whole[1] != -7 || back[1] != -15.5)
        return 9;
    L most = __builtin_elementwise_max(wide, L{1, -8});
    L size = __builtin_elementwise_abs(wide);
    if (most[0] != 1 || most[1] != -7.75L || size[1] != 7.75L)
        return 10;
    if (__builtin_reduce_max(wide) != 0.5L || __builtin_reduce_min(wide) != -7.75L)
        return 11;
    if (__builtin_reduce_add(W{40, 2}) != 42 || __builtin_reduce_mul(W{-6, 7}) != -42)
        return 12;
    Two chosen = less ? known : b;
    if (chosen[0] != 5 || chosen[1] != 4)
        return 13;
    static_assert(known[1] == 4.0L);
    static_assert(__builtin_reduce_mul(W{-6, 7}) == -42 && __builtin_reduce_add(W{-1, -1}) == -2 && __builtin_reduce_xor(W{(__int128)1 << 100, 1}) == ((__int128)1 << 100 | 1) && __builtin_reduce_min(W{-6, (__int128)1 << 90}) == -6);
    if (counted({{1, 2}}, 10, 100) != 112 || owned({{3, 4}}, {5}) != 8 || destroyed != 5)
        return 14;
    return 0;
}
