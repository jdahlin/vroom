/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.const]/13: an immediate invocation inside another is part of its
   constant expression and need not be one itself; what is the object of a call
   is no argument of it (clang's reading).  The lines are clang's. */
struct A {
    int *p = new int(42);
    consteval int read() const { return *p; }
    consteval A self() const { return *this; }
    consteval int size() const { return 1; }
    constexpr ~A() { delete p; }
    constexpr A() = default;
    constexpr A(const A &a) : p(new int(*a.p)) {}
};
consteval A made() { return A(); }
consteval int read(const A &a) { return *a.p; }
consteval int second(int, int b) { return b; }

int absorbed = read(made());
int twice = second(read(made()), read(A()));
void body(int n)
{
    int a = read(made());
    a += second(1, read(made()));
    made();
    read(made()) + n;
    second(n, read(made()));
}
int object = made().read();
template <class T> int instantiated() { return read(made()) + T(made().read()); }
int used = instantiated<int>();
