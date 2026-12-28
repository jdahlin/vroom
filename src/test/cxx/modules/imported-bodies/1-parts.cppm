// the bodies of an imported unit's functions are analysed when they are used: each way to use one
module;
inline int trace[16];
inline int traced = 0;
inline void note(int x) { trace[traced++] = x; }
struct Hidden { int v; Hidden(int v) : v(v) {} ~Hidden() { note(v); } };
inline int through(int x) { Hidden h(x); return h.v; }
export module parts;
export using ::trace;
export using ::traced;
// by a virtual table alone, its destructor's subobjects by it
export struct Base { virtual int kind() { return 1; } virtual ~Base() { note(10); } };
export struct Member { ~Member() { note(20); } };
export struct Derived : Base { Member m; int kind() override { return through(2); } };
export inline Base *make() { return new Derived; }
// in a constant expression, in an unevaluated operand, and one that calls a later one
export constexpr int later(int x);
export constexpr int cube(int x) { return x * later(x); }
constexpr int later(int x) { return x * x; }
export inline long only_named(int) { return 0; }
// by a default argument, a default member initializer, a template, an address
inline int seven() { return through(7); }
export inline int defaulted(int x = seven()) { return x; }
export struct Counted { int n = seven() + 1; };
export template <class T> int applied(T f) { return f(3) + seven(); }
export inline int twice(int x) { return x + x; }
export using Function = int (*)(int);
export inline Function chosen() { return twice; }
// a static local, one object however many call it; a closure in a body; a friend; an operator
export inline int &counter() { static int n = seven(); return n; }
export inline int closed(int x) { return [x](int y) { return x * y + twice(y); }(4); }
export struct Pair {
    int a, b;
    friend int sum(Pair p) { return p.a + p.b; }
    friend int product(Pair p) { return p.a * p.b; }
    bool operator==(const Pair &o) const { return twice(a) == twice(o.a) && b == o.b; }
    explicit operator bool() const { return sum(*this) != 0; }
};
// a name that a later declaration would take from it
inline int which(long) { return 1; }
export inline int bound() { return which(0); }
inline int which(int) { return 2; }
export inline int bound_later() { return which(0); }
// nothing uses this one, and it calls what is defined nowhere
int nowhere();
export inline int unused() { return nowhere(); }
// a use before the definition, by a function whose type its body gives, which does not wait
struct Early { int value() const; Early(int); int held; };
export inline auto uses_early(int x) { return Early(x).value(); }
inline int Early::value() const { return held; }
inline Early::Early(int x) : held(x + 1) {}
