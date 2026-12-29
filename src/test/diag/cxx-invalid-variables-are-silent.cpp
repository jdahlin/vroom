/* diag-vxx-flags: -std=c++23 -Wall */
/* diag-mode: -fsyntax-only */
/* [dcl.init] a variable whose declaration was an error causes no more of them, but for its class's own members */
struct NoDefault { NoDefault(int); };
template <class T> struct Broken { static_assert(sizeof(T) == 0, "no"); T value; };
void f()
{
    NoDefault a;
    a.x = 1;
    Unknown b;
    b.x = 1;
    auto c = undeclared;
    c.y = 2;
    Broken<int> d;
    d.value = 1;
}
