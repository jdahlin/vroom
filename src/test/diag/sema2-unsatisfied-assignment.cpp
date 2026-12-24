/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.constr.atomic]/3: a constraint that an assignability made
   false is explained where it is found and where its satisfaction is
   remembered; another false static member is an error, whatever the unit
   asked before */
namespace std {
template <class T, class U>
constexpr bool is_assignable_v = __is_assignable(T, U);
}
template <class T> struct Unrelated {
    static constexpr bool value = sizeof(T) > 100;
};
static_assert(!__is_assignable(int &, void));
template <class T>
    requires Unrelated<T>::value
void f(T) {}
template <class T>
    requires std::is_assignable_v<T &, void>
void g(T) {}
void h()
{
    f(1);
    g(1);
    g(1);
}
