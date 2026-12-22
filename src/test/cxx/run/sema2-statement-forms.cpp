/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: case ranges ([ext:gnu_case_ranges]), condition declarations, labels
   and gotos, executed, evaluated at compile time and instantiated */
extern "C" int putchar(int);
void put(const char *s) { for (; *s; s++) putchar(*s); }
void num(long n) { if (n < 0) { putchar('-'); n = -n; } if (n > 9) num(n / 10); putchar('0' + n % 10); }
int p(const char *s, long n) { put(s); num(n); put(" "); return 0; }
int nl() { put("\n"); return 0; }
constexpr int sw(int x) {
    int r = 0; int i = 0; if (x < 0 && x > -2 || x == 9) return 99;
    switch (x) {
    case 1 ... 3: r = 1; break;
    case 10: { r = 5; if (x == 11) { case 11: r += 7; } break; }
    case -4 ... -2: return -1;
    case 20: for (i = 0; i < 3; i++) { r += 10; if (i > 5) { case 21: r = 100; } }
        break;
    
    }
    return r;
}
static_assert(sw(2) == 1 && sw(10) == 5 && sw(11) == 7 && sw(-3) == -1 && sw(-1) == 99);
static_assert(sw(20) == 30);
constexpr int w(int n) { int s = 0; while (int k = n) { s += k; n--; if (k == 3) continue; if (s > 100) break; } for (int i = 0; int j = 4 - i; i++) s += j * 1000; return s; }
static_assert(w(5) == 10015);
constexpr int rf() { int a[4]; int n = 0; for (int &x : a) x = n++; int s = 0; for (auto x : a) s += x; return s; }
template <class T> constexpr int f(T x) {
    if constexpr (sizeof(T) == 1) { return 1; } else if constexpr (sizeof(T) == 4) { int s = 0; while (T k = x) { s += k; x--; } return s; }
    else return 8;
}
static_assert(f('a') == 1 && f(4) == 10 && f(4LL) == 8);
template <class T> int g(T x) {
    int s = 0;
    switch (T y = x) { case 1: s = 1; case 2: s += 2; break; case 3 ... 5: s = 35; goto end; default: s = 9; }
    s += 100;
again:
    if (s < 1000) { s *= 2; goto again; }
end:
    for (T i = 0; T j = 3 - i; i++) s += j;
    return s;
}
enum class E { A, B, C };
int e(E x) { switch (x) { case E::A: return 1; case E::B: return 2; default: return 3; } }
template <class T> int h(T x) { switch (x) { case E::A: return 1; case E::B: return 2; case E::C: return 4;} return 0; }
template <class C> int tot(C &c) { int s = 0; for (const auto &v : c) { if (v == 2) continue; s += v; } return s; }
struct V { int d[3]; const int *begin() const { return d; } const int *end() const { return d + 3; } };
unsigned long long u(unsigned long long x) { switch (x) { case 0x8000000000000000ull ... 0xffffffffffffffffull: return 1; case 5: return 2; } return 3; }
int uc(unsigned char x) { switch (x) { case 200 ... 255: return 1; case 0: return 2; } return 3; }
int main() {
    p("a", g(1)); p("a", g(2LL)); p("a", g(4)); p("a", g('x')); nl();
    p("e", e(E::B)); p("e", h(E::C)); nl();
    V v; v.d[0] = 1; v.d[1] = 2; v.d[2] = 5; int a[3]; for (int &x : a) x = 2; a[1] = 7;
    p("t", tot(v)); p("t", tot(a)); nl();
    p("u", u(~0ull)); p("u", u(5)); p("u", u(6)); p("u", uc(255)); p("u", uc(0)); p("u", uc(9)); nl();
    volatile int n = 20; p("s", sw(n)); n = 21; p("s", sw(n)); n = 11; p("s", sw(n)); n = 9; p("w", w(n)); nl();
}
