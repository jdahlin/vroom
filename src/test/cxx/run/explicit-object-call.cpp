/* [dcl.fct]/6, [over.match.funcs]/4, [expr.call]/7, [class.mfct.non.static]/3
   (C++23): a member function with an explicit object parameter: the object
   expression is the first argument, there is no `this`; deduced from the
   object (deducing this), by value, by reference, const, in a template, in
   an overload set, through a pointer, a derived class and a temporary; its
   Itanium name has H after N (_ZNH...) */
/* cxx-run-flags: -std=c++23 */
struct S {
    int v = 5;
    int get(this S &self) { return self.v; }
    int add(this const S &self, int x) { return self.v + x; }
    int copy(this S self) { self.v += 100; return self.v; }
    template <class T> auto tmpl(this T &&self, int y) { return self.v + y; }
    int over(this S &, int) { return 1; }
    int over(this S &, long) { return 2; }
    int again(this S &self, int n) { return n ? self.again(n - 1) + 1 : self.get(); }
    int operator()(this const S &self, int a) { return self.v * a; }
    int operator[](this const S &self, int i) { return self.v + i; }
    int operator+=(this S &self, int i) { return self.v += i; }
    static int s(int a) { return a; }
};
struct D : S {
    int w = 7;
};
template <class T> struct Holder {
    T value;
    template <class Self> decltype(auto) get(this Self &&self) { return (self.value); }
    template <class Self> T plain(this Self &&self, T extra) { return self.value + extra; }
};
struct Counter {
    int n = 0;
    Counter &bump(this Counter &self) { self.n++; return self; }
};
int main()
{
    S s;
    D d;
    const S c;
    int r = 0;
    r += s.get();                  /* 5 */
    r += s.add(2);                 /* 7 */
    r += c.add(1);                 /* 6 */
    r += s.copy();                 /* 105, s unchanged */
    r += s.tmpl(3);                /* 8 */
    r += d.tmpl(4);                /* 9 */
    r += c.tmpl(1);                /* 6 */
    r += S{}.tmpl(2);              /* 7 */
    r += s.over(1) + s.over(1L);   /* 3 */
    r += s.again(3);               /* 8 */
    r += s(2);                     /* 10 */
    r += s[3];                     /* 8 */
    r += (s += 1);                 /* 6 */
    int (*p)(S &) = &S::get;
    r += p(s);                     /* 6 */
    r += (&s)->add(1);             /* 7 */
    r += d.get() + d.add(1);       /* 6 + 7 */
    S *ps = &s;
    r += ps->get();                /* 6 */
    Holder<int> h{40};
    h.get() = 41;
    r += h.get();                  /* 41 */
    r += h.plain(1);               /* 42 */
    r += Holder<int>{3}.get();     /* 3 */
    Counter k;
    k.bump().bump().bump();
    r += k.n;                      /* 3 */
    r += S::s(1);
    return r & 127;
}
