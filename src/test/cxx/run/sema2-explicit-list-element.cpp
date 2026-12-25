/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.return]: a type-dependent operand in a void function
   template; [dcl.init.list]/3.9: a direct-list-initialized scalar by an
   explicit conversion function */
struct D { int v; constexpr explicit operator unsigned() const { return v; } };
bool eq(const D &x, const D &y) { return unsigned{x} == unsigned{y}; }
int count;
template <class T> void bump(T n) { count += n; }
template <class T> void twice(T n) { bump(n); return bump(n); }
int main()
{
    D a{3}, b{3};
    unsigned u{a};
    twice(2);
    return !(eq(a, b) && u == 3 && count == 4);
}
