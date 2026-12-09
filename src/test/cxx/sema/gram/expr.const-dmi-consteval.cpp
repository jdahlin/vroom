// [expr.const]/18: immediate invocation in a default member initializer:
// escalates an enclosing immediate-escalating template function, or is
// ill-formed at the default member initializer otherwise.
struct S {
    int a;
    static consteval int f(int &x) { return --x; }
    int b = f(a); // expected-error {{not a constant expression}}
};
S s = {1};

namespace escalate {
consteval int dbl(int i) { return 2 * i; }
struct T {
    int a = 0;
    int b = dbl(a);
};
template <typename X> constexpr bool test(X i) {
    T t{i};
    return t.b == 2 * i;
}
static_assert(test(21));
} // namespace escalate
