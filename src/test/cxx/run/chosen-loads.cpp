/* Loads through a reference that a choice made: std::min's and std::max's, with NaN and both zeros, narrow
   and signed types, fields, slots, and stores between the choice and the load. */
extern "C" int printf(const char *, ...);
template <class T> const T &mn(const T &a, const T &b) { return b < a ? b : a; }
template <class T> const T &mx(const T &a, const T &b) { return a < b ? b : a; }
template <class T> const T &mn2(const T &a, const T &b) { return a < b ? a : b; }
template <class T> const T &mx2(const T &a, const T &b) { return b < a ? a : b; }
template <class T> [[gnu::noinline]] void all(const T *p, T *o) { T a = mn(p[0], p[1]), b = mx(p[0], p[1]), c = mn2(p[0], p[1]), d = mx2(p[0], p[1]); o[0] = a, o[1] = b, o[2] = c, o[3] = d; }
template <class T> [[gnu::noinline]] T clamp(const T *p) { return mx(p[0], mn(p[1], p[2])); }
template <class T> [[gnu::noinline]] T written(T *p, T *q, T v) { const T &r = mn(p[0], p[1]); *q = v; return r; }
template <class T> [[gnu::noinline]] T local(T a, T b) { T x[2] = {a, b}; const T &r = mx(x[0], x[1]); x[0] = b; return r; }
struct S { int key; int value; };
[[gnu::noinline]] int field(const S *a, const S *b) { int s = a->value + b->value; const S &c = a->key < b->key ? *a : *b; return c.value * 3 + s; }
[[gnu::noinline]] int bump(int *a, int *b) { int &r = *a < *b ? *a : *b; r += 5; return *a * 100 + *b; }
[[gnu::noinline]] int as_signed(const unsigned char *p) { const unsigned char *r = p[0] < p[1] ? p : p + 1; return *reinterpret_cast<const signed char *>(r); }
template <class T> void show(T a, T b, T c)
{
    T p[3] = {a, b, c}, o[4];
    all(p, o);
    for (T x : o) printf("%g/%d ", (double)x, __builtin_signbit((double)x) != 0);
    printf("%g ", (double)clamp(p));
    for (int i = 0; i < 2; i++) { T q[2] = {a, b}; printf("%g ", (double)written(q, &q[i], c)); }
    printf("%g\n", (double)local(a, b));
}
int main()
{
    const float nan = __builtin_nanf(""), f[] = {-1.5f, -0.0f, 0.0f, 2, nan};
    for (float x : f) for (float y : f) { show<float>(x, y, 1); show<double>(x, y, 1); }
    const int v[] = {-128, -1, 0, 1, 127};
    for (int x : v) for (int y : v) {
        show<signed char>(x, y, 3), show<unsigned char>(x, y, 3), show<short>(x * 256, y * 256, 9), show<unsigned>(x, y, 7), show<long long>(x * 0x100000000ll, y * 0x100000000ll, 4);
        S a = {x, 10}, b = {y, 20};
        int m = x, n = y;
        unsigned char c[2] = {(unsigned char)x, (unsigned char)y};
        printf("%d %d %d\n", field(&a, &b), bump(&m, &n), as_signed(c));
    }
}
