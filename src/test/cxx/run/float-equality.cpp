/* Floats compared for equality as values, in selects of both orders and on both sides of a branch, with
   NaN, both zeros, infinities and denormals, in registers and beside values that stay live. */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
template <class T> N bool equal(T a, T b) { return a == b; }
template <class T> N bool unequal(T a, T b) { return a != b; }
template <class T> N int mixed(T a, T b, T c) { return ((a == 0) ^ (b == 0)) + 2 * (b != c) + 4 * (a == c) + 8 * !(a == b); }
template <class T> N long long first(T a, T b, long long x, long long y) { return a == b ? x : y; }
template <class T> N long long second(T a, T b, long long x, long long y) { return a != b ? x : y; }
template <class T> N long long flipped(long long x, long long y, T a, T b) { return a == b ? y : x; }
template <class T> N int narrow(T a, T b, int x) { return a == b ? x : x + 1; }
template <class T> N int same(T a, T b, int x) { return a != b ? x : x; }
template <class T> N T chosen(T a, T b, T c) { return a == b ? c : a; }
template <class T> N int branch(T a, T b, int *n) { if (a == b) { ++*n; return 1; } return 2 + (a != a); }
template <class T> N int counted(const T *p, int n, T x) { int c = 0; for (int i = 0; i < n; i++) c += p[i] == x; return c; }
template <class T> N int kept(T a, T b) { bool e = a == b; int n = 0; if (e) n = 5; return n + e + (e ? 10 : 20); }
template <class T> N bool folded(const T *p) { return p[0] == p[1]; }
template <class T> void all(const char *name, const T (&v)[9]) {
    int n = 0;
    for (T a : v) {
        printf("%s %d:", name, counted(v, 9, a));
        for (T b : v) {
            const T pair[2] = {a, b};
            printf(" %d%d%d%d", equal(a, b), unequal(a, b), mixed(a, b, a), folded(pair));
            printf(",%lld,%lld,%lld", first(a, b, 1ll << 40, 7), second(a, b, 1ll << 40, 7), flipped(3, 1ll << 33, a, b));
            printf(",%d,%d,%g,%d,%d", narrow(a, b, 4), same(a, b, 6), __builtin_isnan(chosen(a, b, T(2))) ? -99.0 : (double)chosen(a, b, T(2)), branch(a, b, &n), kept(a, b));
        }
        printf(" %d\n", n);
    }
}
int main() {
    const float f[9] = {0.f, -0.f, 1.f, -1.f, 1e-45f, __builtin_inff(), -__builtin_inff(), __builtin_nanf(""), 3.5f};
    const double d[9] = {0., -0., 1., -1., 5e-324, __builtin_inf(), -__builtin_inf(), __builtin_nan(""), 3.5};
    all("float", f);
    all("double", d);
}
