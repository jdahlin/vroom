/* [dcl.constexpr]/2: a member function declared consteval, an operator or
   a conversion function too, is an immediate function; [expr.const]/13:
   each call of it outside an immediate function context is an immediate
   invocation (no call and no symbol for it, as clang) */
struct A {
    int v;
    consteval A operator+(A o) const { return {v + o.v}; }
    consteval int operator-() const { return -v; }
    consteval int operator[](int i) const { return v + i; }
    consteval int operator()(int i) const { return v * i; }
    consteval bool operator==(const A &o) const { return v == o.v; }
    consteval int plus(int i) const { return v + i; }
    static consteval int twice(int i) { return 2 * i; }
    consteval operator long() const { return v; }
    /* an immediate function context: no immediate invocations in it */
    consteval int both(int i) const { return plus(i) + this->plus(i); }
};

template <class T> struct B {
    T v;
    consteval T operator+(T o) const { return v + o; }
    consteval T get() const { return v; }
};

int main()
{
    static constexpr A a{3}, b{4};
    static constexpr B<int> c{5};
    A sum = a + b;
    long l = a;
    int x = -a + a[1] + a(2) + (a == b) + a.plus(1) + A::twice(5) + a.both(1);
    int y = (c + 1) + c.get();
    return sum.v + l + x + y - 7 - 3 - (-3 + 4 + 6 + 0 + 4 + 10 + 8) - 11;
}
