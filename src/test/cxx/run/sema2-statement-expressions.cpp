/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: statement expressions ([ext:gnu_statement_expressions]): their
   value, the jumps out of them and the objects those destroy; labels as
   values and __label__ */
extern "C" int putchar(int);
void put(const char *s) { for (; *s; s++) putchar(*s); }
void num(long n) { if (n < 0) { putchar('-'); n = -n; } if (n > 9) num(n / 10); putchar('0' + n % 10); }
int p(const char *s, long n) { put(s); num(n); put(" "); return 0; }
int nl() { put("\n"); return 0; }
struct D { int n; D(int n) : n(n) { p("+", n); } D(const D &o) : n(o.n + 10) { p("c", n); } ~D() { p("-", n); } int get() const { return n; } };
#define MAX(a, b) ({ __typeof__(a) x_ = (a); __typeof__(b) y_ = (b); int r_ = 0; if (x_ > y_) r_ = x_; else r_ = y_; r_; })
int s1(int a) { return MAX(a, 3) + ({ int q = a; q *= 2; q; }); }
void s2() { int v = ({ D d(1); d.get(); }); p("v", v); }
void s3() { D e = ({ D d(2); d; }); p("e", e.n); ({ D(3); }); ({ D f(4); f; }); }
int s4(int n) { for (int i = 0;; i++) { D g(i); int k = i + ({ D h(20 + i); if (i == 1) continue; if (i == 3) break; if (i == n) return 77; i; }); p("k", k); } return 1; }
int s5(int n) { D a(5); int r = D(6).get() + ({ if (n) goto out; 7; }); return r; out: p("out", n); return 9; }
constexpr int ce(int a) { return ({ int s = 0; for (int i = 0; i <= a; i++) s += i; s; }); }
static_assert(ce(4) == 10);
template <class T> T tt(T a) { T r = ({ T b = a; b += 1; b; }); ({ again: if (r < 10) { r++; goto again; } }); return r + ({ __label__ l; int c = 0; l: c++; if (c < 3) goto l; c; }); }
int cg(const char *s) {
    void *t = &&add;
    int acc = 1;
next:
    switch (*s++) { case '+': t = &&add; break; case '*': t = &&mul; break; default: goto done; }
    goto *t;
add: acc += 2; goto next;
mul: acc *= 3; goto next;
done: return acc;
}
template <class T> int cgt(T x) { const void *t; if (x > 1) t = &&a; else t = &&b; goto *t; a: return 1; b: return 2; }
void vs(int *p) { ({ *p = 5; }); (void)({ *p += 1; *p; }); }
int main() {
    p("a", s1(1)); p("a", s1(9)); nl(); s2(); nl(); s3(); nl(); p("r", s4(2)); nl(); p("r", s4(9)); nl(); p("r", s5(0)); p("r", s5(1)); nl();
    p("c", ce(3)); p("t", tt(2)); p("t", tt(20L)); nl(); p("g", cg("++*+")); p("g", cgt(1)); p("g", cgt(2)); int z = 0; vs(&z); p("z", z); nl();
}
