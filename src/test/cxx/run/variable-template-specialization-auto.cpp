/* [dcl.spec.auto]: a variable template's partial and explicit
   specializations declared with a placeholder type */
enum class E { s, u };
enum class N { yes, no };
template <class D, class S, E a, E b> inline constexpr auto rel = 7;
template <class D, class S> inline constexpr auto rel<D, S, E::s, E::u> = sizeof(D) > sizeof(S) ? N::yes : N::no;
template <class D, class S> inline constexpr auto rel<D, S, E::u, E::s> = N::no;
template <> inline constexpr auto rel<int, int, E::s, E::s> = 'c';
int main() {
    static_assert(rel<long long, int, E::s, E::u> == N::yes);
    static_assert(rel<long long, int, E::u, E::s> == N::no);
    static_assert(sizeof(rel<int, int, E::s, E::s>) == 1);
    return rel<int, int, E::u, E::u> - 7 + rel<int, int, E::s, E::s> - 99;
}
