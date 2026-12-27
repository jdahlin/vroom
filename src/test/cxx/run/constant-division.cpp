/* Division and remainder by constants of every kind against the divide instruction, whose divisor the
   compiler cannot see: signed and unsigned, 32 and 64 bits, at the edges of the dividend and around
   the multiples of the divisor; and the differences of pointers to elements of many sizes, which
   divide exactly, as a vector uses them. */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
using u32 = unsigned int; using u64 = unsigned long long; using i32 = int; using i64 = long long;
template <class T> N T slow_quotient(T a, const volatile T *d) { return a / *d; }
template <class T> N T slow_remainder(T a, const volatile T *d) { return a % *d; }
template <class T, T D> N T quotient(T a) { return a / D; }
template <class T, T D> N T remainder(T a) { return a % D; }
template <class T, T D> N T both(T a) { return (a / D) ^ (a % D); }
int wrong, checked;
template <class T, T D> void check(T a) {
    if (D == T(-1) && T(-1) < 0 && a == T(T(1) << (sizeof(T) * 8 - 1))) return;
    const volatile T d = D;
    const T q = slow_quotient(a, &d), r = slow_remainder(a, &d);
    checked++;
    if (quotient<T, D>(a) != q || remainder<T, D>(a) != r || both<T, D>(a) != T(q ^ r)) {
        if (wrong++ < 10) printf("%lld / %lld\n", (i64)a, (i64)D);
    }
}
template <class T, T D> void divisor() {
    const T top = T(u64(1) << (sizeof(T) * 8 - 1));
    const T edges[] = {0, 1, 2, T(-1), T(-2), top, T(top + 1), T(top - 1), T(top - 2), D, T(D - 1), T(D + 1), T(0 - D), T(1 - D)};
    for (T a : edges) check<T, D>(a);
    const T most = T(~T(0) < 0 ? T(top - 1) : ~T(0)) / D * D;
    check<T, D>(most), check<T, D>(T(most - 1)), check<T, D>(T(0 - most)), check<T, D>(T(1 - most));
    u64 x = 88172645463325252ull;
    for (int i = 0; i < 40; i++) {
        x ^= x << 13, x ^= x >> 7, x ^= x << 17;
        check<T, D>(T(x)), check<T, D>(T(x >> (i % 60))), check<T, D>(T(T(x) / D * D)), check<T, D>(T(u64(T(x) / D) * u64(D) - 1));
    }
}
template <class T, T... D> void divisors() { (divisor<T, D>(), ...); }
template <int S> struct Of { char bytes[S]; };
template <int S> struct Range {
    Of<S> *first, *last, *end;
    N i64 size() const { return last - first; }
    N bool empty() const { return last - first == 0; }
    N bool full() const { return (u64)(last - first) >= (u64)(end - first); }
    N i64 bytes() const { return (last - first) * (i64)sizeof(Of<S>); }
    N Of<S> *before(Of<S> *to) const { return to - (last - first); }
    N i64 back() const { return first - last; }
};
template <int S> void range() {
    static Of<S> all[40];
    const int counts[] = {0, 1, 7, 39};
    for (int n : counts) {
        const Range<S> r = {all, all + n, all + 39};
        checked++;
        if (r.size() != n || r.empty() != !n || r.full() != (n == 39) || r.bytes() != n * (i64)S || r.before(all + 39) != all + 39 - n || r.back() != -n)
            wrong++, printf("size %d of %d\n", S, n);
    }
}
template <int... S> void ranges() { (range<S>(), ...); }
int main() {
    divisors<i32, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 24, 25, 60, 64, 100, 125, 625, 641, 1000, 3600, 65535, 65536, 65537, 1000003, 0x3fffffff, 0x40000000, 0x7ffffffe, 0x7fffffff, -1, -2, -3, -5, -7, -10, -11, -64, -1000, -0x7fffffff, -0x7fffffff - 1>();
    divisors<u32, 1, 2, 3, 5, 6, 7, 9, 10, 11, 14, 24, 28, 60, 64, 100, 641, 1000, 65537, 1000003, 0x7fffffff, 0x80000000, 0x80000001, 0xaaaaaaab, 0xfffffffe, 0xffffffff>();
    divisors<i64, 1, 2, 3, 5, 6, 7, 10, 11, 24, 48, 100, 1000, 1000000007, 0x100000000, 0x100000001, 0x3fffffffffffffff, 0x4000000000000000, 0x7ffffffffffffffe, 0x7fffffffffffffff, -1, -2, -3, -7, -10, -24, -1000000007, -0x7fffffffffffffff, -0x7fffffffffffffff - 1>();
    divisors<u64, 1, 2, 3, 5, 6, 7, 10, 11, 14, 24, 28, 100, 274177, 1000000007, 0x100000001, 0x7fffffffffffffff, 0x8000000000000000, 0x8000000000000001, 0xaaaaaaaaaaaaaaab, 0xffffffffffffffff>();
    ranges<1, 2, 3, 4, 5, 6, 7, 8, 12, 15, 16, 20, 24, 40, 48, 56, 64, 72, 96, 272, 1000, 1025>();
    printf("%d checked, %d wrong\n", checked, wrong);
}
