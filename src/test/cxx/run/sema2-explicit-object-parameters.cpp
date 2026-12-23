/* cxx-run-flags: -std=c++23 -fsema2 */
/* P0847R7: this T self as the first parameter of a member function, an operator, a member template and a lambda; C++23 */
template <class T, class U> struct Same { static constexpr bool v = false; };
template <class T> struct Same<T, T> { static constexpr bool v = true; };
struct S {
    int v;
    int f(this S self, int k) { self.v++; return self.v + k; }
    int g(this const S &self) { return self.v * 2; }
    int g(this S &&self) { return self.v * 3; }
    template <class Self> auto &&get(this Self &&self) { return static_cast<Self &&>(self).v; }
    int implicit(int k) { return f(k) + g(); }
    int over(int) { return 1; }
    int over(this S &, long) { return 2; }
    int operator+(this const S &a, int b) { return a.v + b; }
    template <class T> int operator-(this T a, int b) { return a.v - b; }
    int operator()(this S &s, int a, int b = 4) { return s.v + a + b; }
    int operator[](this const S &s, int a) { return s.v * a; }
    constexpr int c(this const S &s) { return s.v; }
};
struct D : S { int w; };
template <class T> struct Base {
    template <class Self> int call(this Self &self) { return self.impl(); }
    int plain(this const Base &b, T t) { return b.k + t; }
    int k = 5;
};
struct Impl : Base<int> { int impl() { return 40; } };
template <class T> int use(T t) { return t.call() + t.plain(2) + t.g2(); }
struct Impl2 : Base<long> { int impl() { return 7; } int g2(this auto self) { return self.k; } };
int fact(int n) { auto f = [](this auto self, int n) -> int { if (n < 2) return 1; return n * self(n - 1); }; return f(n); }
int main()
{
    S s{10};
    const S cs{20};
    int r = 0;
    r += s.f(1) == 12 && s.v == 10;
    r += s.g() == 20 && S{1}.g() == 3 && cs.g() == 40;
    s.get() = 11;
    static_assert(Same<decltype(s.get()), int &>::v && Same<decltype(cs.get()), const int &>::v && Same<decltype(S{1}.get()), int &&>::v);
    r += s.v == 11 && s.implicit(2) == 14 + 22;
    r += s.over(1) == 1 && s.over(1l) == 2;
    r += s + 1 == 12 && s - 1 == 10 && s(1) == 16 && s(1, 1) == 13 && s[2] == 22;
    int (*p)(S, int) = &S::f;
    r += p(s, 0) == 12;
    static_assert(Same<decltype(&S::f), int (*)(S, int)>::v);
    D d{{3}, 4};
    r += d.g() == 6 && d.get() == 3;
    S *q = &s;
    r += q->g() == 22;
    Impl i;
    r += i.call() == 40 && i.plain(3) == 8;
    r += use(Impl2()) == 7 + 7 + 5;
    r += fact(5) == 120;
    static_assert(S{4}.c() == 4);
    return r - 11;
}
