/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.type]/6: an object of a member class with a dependent base: a call, a subscript and the other
// operators are the base's, known in the instantiation
extern "C" int printf(const char *, ...);
template <class T, int N> struct Array { T a[N]; T &operator[](unsigned i) { return a[i]; } };
template <class T> struct Callable {
    T v; T operator()(int i) { return v + i; } T &operator*() { return v; } T operator-() { return -v; }
    bool operator==(const Callable &o) const { return v == o.v; }
};
template <class I> struct Set {
    struct Entry { I x; };
    struct Path : Array<Entry, 4> {};
    struct Hidden : private Array<Entry, 4> { using Base = Array<Entry, 4>; using Base::operator[]; };
    struct Fn : Callable<I> {};
    int f(Path &p, Hidden &h) { p[1].x = 4; Entry &e = p[1]; h[2].x = 5; return e.x * 10 + h[2].x; }
    I g(Fn &c) { return c(1) * 100 + *c * 10 + (c == c) - -c; }
};
int main() { Set<int> s; Set<int>::Path p; Set<int>::Hidden h; Set<int>::Fn c{{3}}; printf("%d %d\n", s.f(p, h), s.g(c)); }
