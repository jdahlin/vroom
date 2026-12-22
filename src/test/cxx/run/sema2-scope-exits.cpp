/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: what leaves a scope destroys its objects ([stmt.jump]/2): gotos out
   of blocks to a label after or before them, a condition's variable of each
   iteration ([stmt.while]/2), variable length arrays; labels in dead code
   ([stmt.label]); range-based for over arrays, members and associated
   functions ([stmt.ranged]) */
extern "C" int putchar(int);
void put(const char *s) { for (; *s; s++) putchar(*s); }
void num(long n) { if (n < 0) { putchar('-'); n = -n; } if (n > 9) num(n / 10); putchar('0' + n % 10); }
int p(const char *s, long n) { put(s); num(n); put(" "); return 0; }
int nl() { put("\n"); return 0; }
struct Noisy { int n; Noisy(int n) : n(n) { { p("+", n); put(" "); } } ~Noisy() { { p("-", n); put(" "); } } };
struct D { ~D() { { put("~D "); } } };
int fwd(int k)
{
    {
        D a;
        if (k == 1)
            goto out;
        { D b; if (k == 2) goto out; if (k == 3) goto mid; }
        { put("in "); }
    }
mid:
    { put("mid "); }
out:
    { put("out\n"); }
    return k;
}
int back(int n)
{
    int i = 0;
again:
    D d;
    i++;
    if (i < n)
        goto again;
    { p("i=", i); put(" "); }
    return i;
}
int sw(int x)
{
    switch (int y = x * 2; y) {
    case -5 ... 5: return 1;
    case 6: case 8: { int z; z = y; int i; for (i = 0; i < 2; i++) { case 10: i = 1; z = 3; continue; } return z; }
    default: return 9;
    }
}
int cond(int n)
{
    int sum = 0;
    while (int k = n - 1) { sum += k; n--; if (k == 7) continue; if (k == 3) break; }
    for (int j = 3; int k = j; j--) sum += k * 100;
    if (int q = sum; q > 5) sum++;
    if (int q = sum) sum += 1; else sum = q;
    switch (int c = sum & 1) { case 0: sum += 1000; break; case 1: sum += 2000 + c; }
    return sum;
}
int dead(int x)
{
    switch (x) { int y; case 1: y = 3; return y; break; case 2: if (x > 5) { case 3: return 33; } else return 44; }
    return -1;
}
int arr()
{
    int a[3];
    int s = 0;
    for (int &r : a) r = ++s;
    for (int v : a) s += v;
    for (auto &&v : a) s += v;
    for (int n = 2; const auto v : a) s += v * n;
    for (int v : a) { if (v == 2) continue; if (v == 3) break; s += 100; }
    return s;
}
struct R { int d[4]; int *begin() { return d; } int *end() { return d + 4; } };
namespace N { struct Q { int x[2]; }; const int *begin(const Q &q) { return q.x; } const int *end(const Q &q) { return q.x + 2; } }
template <class T> int total(T &t) { int s = 0; for (auto x : t) s += x; return s; }
template <int K> int tsw(int x) { switch (x) { case K: return 1; case K + 1: return 2; default: goto l; } l: return 3; }
void vla(int n) { for (int i = 1; i < n; i++) { int v[i]; v[i-1] = i; if (i == 2) goto next; { p("v", v[i-1]); put(" "); } next:; } { put("\n"); } }
int main()
{
    for (int k = 0; k < 4; k++) fwd(k);
    back(3); { put("\n"); }
    { p("", sw(-2)); p(" ", sw(3)); p(" ", sw(4)); p(" ", sw(5)); p(" ", sw(7)); put("\n"); } { p("", cond(9)); p(" ", cond(1)); put("\n"); } { p("", dead(1)); p(" ", dead(2)); p(" ", dead(3)); p(" ", dead(4)); put("\n"); } { p("", arr()); put("\n"); } R r; for (int i = 0; i < 4; i++) r.d[i] = i + 1; N::Q q; q.x[0]=5;q.x[1]=6; int s=0; for (int x : r) s+=x; for (int x : q) s+=x; { p("", s); p(" ", total(r)); p(" ", total(q)); put("\n"); } { p("", tsw<4>(4)); p(" ", tsw<4>(5)); p(" ", tsw<4>(6)); put("\n"); } vla(5); return 0;
}
