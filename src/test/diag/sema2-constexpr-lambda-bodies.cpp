/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]/3: what a constexpr function's body does not enclose before
   C++23: a warning in a function written constexpr; a lambda that is not is no
   constexpr function ([expr.prim.lambda.closure]/4).  [dcl.meaning]/1,
   [class.friend]: a declarator-id qualified by a decltype-specifier, and a
   lambda's member as a friend */
namespace n1
{
constexpr int f(int i) { if (i) goto a; return 0; a: return 1; }
} // namespace n1
namespace n2
{
constexpr int f(int i) { static int j; return i; }
} // namespace n2
namespace n3
{
constexpr int f(int i) { if (i) { asm("nop"); } return i; }
constexpr int k = f(0);
} // namespace n3
namespace n4
{
constexpr int f(int i) { struct N { N(); ~N(); }; if (i) { N n; } return i; }
} // namespace n4
namespace n5
{
constexpr int f(int i) { int j; return i; }
constexpr int k = f(0);
auto l = [](int i) { int j; return i; };
constexpr int m = l(0);
} // namespace n5
namespace n6
{
auto l = [](int i) { if (i) goto a; return 0; a: return 1; };
constexpr int m = l(0);
} // namespace n6
namespace n7
{
auto l = [](int i) { a: return 1; };
constexpr int m = l(0);
} // namespace n7
namespace n8
{
auto l = [](int i) constexpr { if (i) goto a; return 0; a: return 1; };
constexpr int m = l(0);
} // namespace n8
namespace n9
{
auto l = [](int i) constexpr { static int j = 0; return i; };
constexpr int m = l(0);
} // namespace n9
namespace n10
{
auto l = [](int i) { if (i) { asm("nop"); } return i; };
constexpr int m = l(0);
} // namespace n10
namespace n11
{
auto l = [](int i) { if (i) { static int j; } return i; };
constexpr int m = l(0);
} // namespace n11
namespace n12
{
auto l = [](int i) { try { return 1; } catch (...) { } return 2; };
constexpr int m = l(0);
} // namespace n12
namespace n13
{
struct N { N(); ~N(); };
auto l = [](int i) { if (i) { N n; } return i; };
constexpr int m = l(0);
} // namespace n13
namespace n14
{
struct N { N(); ~N(); };
auto l = [](auto i) { if (i) { N n; } return i; };
constexpr int m = l(0);
} // namespace n14
namespace n15
{
struct N { N(); ~N(); };
template <class T> constexpr auto g() { return [](int i) { if (i) { T n; } return i; }; }  constexpr int m = g<N>()(0);
constexpr int n = g<int>()(0);
} // namespace n15
namespace n16
{
auto l = [](auto i) { if (i) goto a; return 0; a: return 1; };
constexpr int m = l(0);
} // namespace n16
namespace n17
{
auto L = [](auto){};
class F1 { template<class T> friend void decltype(L)::operator()(T); };
} // namespace n17
namespace n18
{
auto L = [](auto){};
class F1 { template<class T> friend auto decltype(L)::operator()(T) const; };
} // namespace n18
namespace n19
{
auto M = [](int){};
class F2 { friend void decltype(M)::operator()(int) const; };
} // namespace n19
namespace n20
{
auto M = [](int){};
class F2 { friend auto decltype(M)::operator()(int) const; };
} // namespace n20
namespace n21
{
auto M = [](int){};
using X = decltype(M);
class F2 { friend auto X::operator()(int) const; };
} // namespace n21
namespace n22
{
struct Q { void f(); };
void decltype(Q())::f() {}
} // namespace n22
namespace n23
{
struct Q { void f(); };
struct R { friend void decltype(Q())::f(); };
} // namespace n23
namespace n24
{
struct Q { static int i; };
int decltype(Q())::i = 3;
} // namespace n24
/* [class.copy.ctor]/14: copying the closure copies its array's elements again
   by their constructor (no error) */
namespace copied
{
struct Counted {
    int copies;
    constexpr Counted() : copies(0)
    {
    }
    constexpr Counted(const Counted &from) : copies(from.copies + 1)
    {
    }
};
constexpr int twice()
{
    Counted array[2];
    auto one = [array](int i) { return array[i].copies; };
    auto two = one;
    return two(1);
}
static_assert(twice() == 2);
} // namespace copied
