/* cxx-run-flags: -std=c++20 */
/* vtest-expect exit=0
   [class.access]/6: the names of a template-head's requires-clause and
   type-constraints are used by the member it declares, so a member defined
   outside its class may name private members there (as Chromium's
   InteractiveTestApi::InParallel) */
template <class A, class B> concept Same = __is_same(A, B);
template <class T> concept HasHidden = requires { typename T::Hidden; };

class C {
    struct Hidden {
        struct Inner {};
        int value = 3;
    };
    static constexpr int one = 1;
    template <class... A>
        requires(sizeof...(A) >= 2 && (Same<A, Hidden> && ...))
    static int all(A...);
    template <int N>
        requires(one == N)
    int number();
    template <Same<Hidden> A> int constrained(A);
    template <class A>
        requires Same<A, Hidden>
    struct Nested {
        template <class B>
            requires Same<B, Hidden::Inner>
        int inner(B);
    };
    template <class A>
        requires Same<A, Hidden>
    static const int variable;
    template <class A>
        requires Same<A, Hidden>
    friend int befriended(A a);

  public:
    static int run();
};
template <class... A>
    requires(sizeof...(A) >= 2 && (Same<A, C::Hidden> && ...))
int C::all(A... a)
{
    return (a.value + ...);
}
template <int N>
    requires(C::one == N)
int C::number()
{
    return N;
}
template <Same<C::Hidden> A> int C::constrained(A a)
{
    return a.value + 1;
}
template <class A>
    requires Same<A, C::Hidden>
template <class B>
    requires Same<B, C::Hidden::Inner>
int C::Nested<A>::inner(B)
{
    return 5;
}
template <class A>
    requires Same<A, C::Hidden>
const int C::variable = 7;
template <class A>
    requires Same<A, C::Hidden>
int befriended(A a)
{
    return a.value + 5;
}
/* (whether a requirement holds is the outsider's still) */
template <class T>
    requires HasHidden<T>
char hidden(T *);
template <class T> int hidden(...);
static_assert(sizeof(hidden<C>(nullptr)) == sizeof(int));

int C::run()
{
    if (all(Hidden(), Hidden()) != 6)
        return 1;
    if (C().number<1>() != 1 || C().constrained(Hidden()) != 4)
        return 2;
    if (Nested<Hidden>().inner(Hidden::Inner()) != 5)
        return 3;
    if (variable<Hidden> != 7 || befriended(Hidden()) != 8)
        return 4;
    return 0;
}
int main() { return C::run(); }
