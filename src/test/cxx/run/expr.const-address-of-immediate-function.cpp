/* cxx-run-flags: -fsema2 */
/* [expr.prim.id]/3: an immediate function's address is taken inside an
   immediate invocation or a constant expression, whatever is around it.
   [namespace.std]/6: std::move named in an unevaluated operand. */
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T>
constexpr typename remove_reference<T>::type &&move(T &&t) noexcept
{
    return static_cast<typename remove_reference<T>::type &&>(t);
}
} // namespace std
namespace names {
using Moved = decltype(std::move<int &>);
static_assert(noexcept(std::move<int &>));
static_assert(requires { std::move<int &>; });
} // namespace names
namespace addresses {
consteval int c() { return 1; }
consteval int c(int) { return 2; }
consteval int one() { return 1; }
consteval int apply(int (*f)()) { return f(); }
int x = apply(one);
int x2 = apply(c);
struct S { int v; consteval S(int (*f)()) : v(f()) {} };
S s(one);
S s2{one};
template <class F> consteval int tapply(F f) { return f(); }
int y = tapply(one);
constexpr int ap(int (*f)()) { return f(); }
int a[ap(one)];
enum E { e = ap(one) };
template <int N> struct I {};
I<ap(one)> i;
int sw(int n) { switch (n) { case ap(one): return 1; } return 0; }
template <class T> consteval int tc(T) { return 1; }
constexpr int ap2(int (*f)(), int) { return f(); }
template <class T> struct In { static_assert(ap2(one, T()) == 1); static_assert(ap(one) == 1); };
In<int> in;
template <class T> int paren() { return (one)() + (tc)(T(1)); }
int z = paren<int>();
int amp = apply(&one);
static_assert(ap(&one) == 1);
consteval int refapply(int (&f)()) { return f(); }
int rr = refapply(one);
consteval int inner() { int (*p)() = one; return p(); }
int ii = inner();
} // namespace addresses
int main()
{
    using namespace addresses;
    if (x != 1 || x2 != 1 || s.v != 1 || s2.v != 1 || y != 1 || z != 2)
        return 1;
    if (sizeof(a) != sizeof(int) || e != 1 || sw(1) != 1 || sw(2) != 0)
        return 2;
    if (amp != 1 || rr != 1 || ii != 1)
        return 3;
    return 0;
}
