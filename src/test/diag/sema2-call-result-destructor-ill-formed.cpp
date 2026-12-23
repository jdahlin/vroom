/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.call], [class.temporary], [class.dtor]/15: a call's result is
   destroyed, by a direct or an indirect call alike, in every operand but a
   decltype's own */
struct X {
    ~X() = delete;
};
X made();
X (*pointer)();
void taken(X *);
void given(int);
constexpr bool direct = noexcept(made());
constexpr bool indirect = noexcept(pointer());
constexpr int size = sizeof(pointer());
using Left = decltype((made(), 0));
using Argument = decltype(given((pointer(), 0)));
struct Y {
    X member();
    X operator+(int);
};
Y y;
constexpr bool member = noexcept(y.member());
constexpr bool operated = noexcept(y + 1);
template <class T> void instantiated(T t)
{
    constexpr bool b = noexcept(t());
}
void use()
{
    instantiated(pointer);
}
struct Z;
Z incomplete();
Z (*through)();
constexpr bool of_incomplete = noexcept(through());
constexpr bool of_incomplete_direct = noexcept(incomplete());
