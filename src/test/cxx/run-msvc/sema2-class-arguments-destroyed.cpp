/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.call]/7, [impl.clang]: in the Microsoft ABI the function called destroys its class parameters, first to last; output = cl 19.52 */
extern "C" int printf(const char *, ...);
struct A { int i; A(int i) : i(i) {} A(const A &a) : i(a.i + 1) { printf("copy %d\n", i); } ~A() { printf("~A %d\n", i); i = 0; } };
struct M { long long a, b; M(int i) : a(i), b(i) {} M(M &&m) : a(m.a), b(m.b) { m.a = 0; } };
struct U { int i; U(int i) : i(i) {} };
struct P { int i; };
class Q { int i; public: void set(int v) { i = v; } int get() { return i; } };
struct D : P { int j; };
struct E { int i = 4; };
struct F { int i; F &operator=(const F &o) { i = o.i; return *this; } };
extern "C" { A make(int i); U makeu(int i); P makep(int i); D maked(int i); Q makeq(int i); E makee(int i); F makef(int i); int f(A a, int j, A b); long long g(M m, int k); int un(A, int k); int up(U u, Q q, D d, int k); }
A make(int i) { return A(i); } U makeu(int i) { return U(i); } P makep(int i) { return P{i}; } D maked(int i) { D d; d.i = i; d.j = 1; return d; }
Q makeq(int v) { Q q; q.set(v); return q; } E makee(int i) { E e; e.i += i; return e; } F makef(int i) { F f; f.i = i; return f; }
int f(A a, int j, A b) { printf("in f\n"); return a.i * 10 + b.i + j; }
long long g(M m, int k) { return m.a + m.b + k; } int un(A, int k) { printf("in un\n"); return k; }
int up(U u, Q q, D d, int k) { return u.i + q.get() + d.j + k; }
int main() { { A one(1); int r = f(one, 100, A(5)); printf("%d after\n", r); r = (int)g(M(4), 1); printf("%d\n", r); r = un(make(7), 2); printf("%d\n", r);
 int (*p)(A, int, A) = f; r = p(2, 3, 4); printf("%d %d\n", r, un(3, 4)); } 
 printf("u %d\n", makeu(9).i); printf("p %d\n", makep(8).i); printf("d %d\n", maked(3).j); printf("q %d\n", makeq(6).get()); printf("e %d\n", makee(6).i); printf("f %d\n", makef(6).i); printf("up %d\n", up(U(1), makeq(2), maked(3), 4)); }
