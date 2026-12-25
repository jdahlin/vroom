/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.fct.spec]/3: explicit and inline constructors, direct
// initialization of them; [ext:gnu_extension_keyword]: __extension__.
struct A {
    int v;
    inline A(int x) : v(x) {}
    explicit A(int x, int y) : v(x + y) {}
};
struct B { int v; inline B() : v(0) {} explicit B(int x) : v(x) {} };
int f()
{
    __extension__ int x = __extension__ 3;
    A a(1, 2);
    A b{1, 2};
    B c{x};
    B d;
    return a.v + b.v + c.v + d.v;
}
int main() { return f() - 9; }
