/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.mem]/6, /7: a default argument written in a class is analysed once
   the outermost class is complete: a nested class's, a member template's, a
   partial specialization's, a friend's and a friend template's */
struct Outer {
    int two(int a, int b = later, int c = sizeof(Outer) > 0) { return a + b * 10 + c * 100; }
    struct Inner {
        int in(int a = Outer::later + 1) { return a; }
        template <class T> T tm(T v, int k = later * 2) { return v + k; }
        template <class T> struct Deep { T h(T t = T(later), int = 1) { return t; } };
        template <class T> struct Deep<T *> { int h(int t = later * 3) { return t; } };
    };
    friend int fr(Outer *, int a = later * 4) { return a; }
    template <class T> friend int frt(T, int a = later * 5) { return a; }
    template <class T> Outer(T, int = later) {}
    Outer() = default;
    int lam(int a = [](int q = 6) { return q * later; }(), int b = [] { return 7; }()) { return a * 100 + b; }
    static const int later = 3;
    static int one(int k = later) { return k; }
    static int sum(int a = one(), int b = one(2)) { return a + b; }
};
template <class U> struct TO {
    int f(U a = U(5), int b = N) { return a + b; }
    template <class V> int h(U u, V v = V(8), int n = N) { return u + v + n; }
    template <class V> friend int tf(TO, V, int n = N * 2) { return n; }
    static const int N = 4;
};
int main()
{
    Outer o; Outer::Inner i; Outer::Inner::Deep<int> d; Outer::Inner::Deep<int *> dp; TO<int> t;
    int got[] = {o.two(1), i.in(), i.tm(1), d.h(), dp.h(), fr(&o), frt(&o), o.lam(), Outer::sum(), t.f(), t.h<int>(1), tf(t, 1)};
    int want[] = {131, 4, 7, 3, 9, 12, 15, 1807, 5, 9, 13, 8};
    Outer c(1.5);
    for (int k = 0; k < 12; k++) if (got[k] != want[k]) return k + 1;
    return 0;
}
