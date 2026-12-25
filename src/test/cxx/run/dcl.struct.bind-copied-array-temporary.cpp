/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.struct.bind]/1: a binding without a ref-qualifier copies the array, so
// the temporary the array is part of ends with the full-expression
// ([class.temporary]/4); a reference binding extends it (/6).
extern "C" int printf(const char *, ...);
struct G { int *h; constexpr G(int &m) : h(&m) { m = 1; } constexpr ~G() { *h = 0; } };
struct Copied {
    int v;
    Copied(int n) : v(n) {}
    Copied(const Copied &o) : v(o.v) { printf("copy %d ", v); }
    ~Copied() { printf("~%d ", v); }
};
struct Q {
    G g;
    int r[2][2] = {{1, 2}, {3, 4}};
    int w[2] = {5, 6};
    constexpr Q(int &m) : g(m) {}
};
struct Whole { Copied c[2] = {1, 2}; ~Whole() { printf("~Whole "); } };

constexpr int row() { int m = 0; auto [a, b] = Q(m).r[1]; return m * 100 + a * 10 + b; }
constexpr int member() { int m = 0; const auto [a, b] = Q(m).w; return m * 100 + a * 10 + b; }
constexpr int pointer() { int m = 0; auto p = &Q::w; auto [a, b] = Q(m).*p; return m * 100 + a * 10 + b; }
constexpr int extended() { int m = 0; auto &&[a, b] = Q(m).r[1]; return m * 100 + a * 10 + b; }
int kept_m;
int kept() { static auto [a, b] = Q(kept_m).r[1]; return kept_m * 100 + a * 10 + b; }
static_assert(row() == 34 && member() == 56 && pointer() == 56 && extended() == 134);

int main()
{
    printf("%d %d %d %d %d\n", row(), member(), pointer(), extended(), kept());
    {
        auto [a, b] = Whole().c;
        printf("in %d %d ", a.v, b.v);
    }
    printf("\n");
    for (int i = 0; i < 2; i++) {
        int m = 0;
        if (auto [a, b] = Q(m).r[i]; a) printf("%d %d %d\n", m, a, b);
    }
}
