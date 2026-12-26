/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* (its C library has no function wmemmove, an inline one of <wchar.h>) */
/* memcpy and memmove in constant expressions copy every element of an array
   whose address they are given, and the same as at run time */
extern "C" int printf(const char *, ...);
struct Pair {
    char k;
    short s;
};
struct Assigned {
    int n;
    constexpr Assigned(int n) : n(n) {}
    Assigned(const Assigned &) = default;
};
struct Sums {
    int whole, rows, moved, pairs, assigned, words;
};
constexpr Sums sums()
{
    Sums r{};
    int a[4] = {1, 2, 3, 4};
    int b[4] = {};
    __builtin_memcpy(&b, &a, sizeof a);
    r.whole = b[0] * 1000 + b[1] * 100 + b[2] * 10 + b[3];
    int m[3][2] = {1, 2, 3, 4, 5, 6};
    __builtin_memmove(m + 1, m, 2 * sizeof m[0]);
    r.rows = m[0][0] * 100000 + m[0][1] * 10000 + m[1][0] * 1000 +
             m[1][1] * 100 + m[2][0] * 10 + m[2][1];
    __builtin_memmove(a, a + 1, 3 * sizeof(int));
    r.moved = a[0] * 1000 + a[1] * 100 + a[2] * 10 + a[3];
    Pair p[2][2] = {1, 2, 3, 4, 5, 6, 7, 8};
    __builtin_memcpy(&p[0], &p[1], sizeof p[0]);
    r.pairs = p[0][0].k * 1000 + p[0][0].s * 100 + p[0][1].k * 10 + p[0][1].s;
    Assigned x[2] = {1, 2};
    __builtin_memcpy(x, x + 1, sizeof x[0]);
    r.assigned = x[0].n * 10 + x[1].n;
    wchar_t w[3] = {1, 2, 3};
    __builtin_wmemmove(w + 1, w, 2);
    r.words = w[0] * 100 + w[1] * 10 + w[2];
    return r;
}
static void show(const Sums &r)
{
    printf("%d %d %d %d %d %d\n", r.whole, r.rows, r.moved, r.pairs,
           r.assigned, r.words);
}
constexpr Sums constant = sums();
int main()
{
    show(constant);
    show(sums());
    return 0;
}
