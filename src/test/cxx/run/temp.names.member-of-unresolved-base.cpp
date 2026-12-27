/* [temp.names]/2: a member template of a base that an alias computes, used
   through a specialization that does not depend on a template parameter, takes
   its < without the keyword template: in a base-specifier, a declaration, a
   parameter and a template argument (Boost.OpenMethod's registries) */
template <class... T> struct List {
};
template <template <class...> class F, class L> struct Apply;
template <template <class...> class F, template <class...> class L, class... T>
struct Apply<F, L<T...>> {
    using type = F<T...>;
};
template <template <class...> class F, class L>
using apply = typename Apply<F, L>::type;
template <class L, class... More> struct Append;
template <class... T, class... More> struct Append<List<T...>, More...> {
    using type = List<T..., More...>;
};

template <class... Policies> struct Registry {
    using policies = List<Policies...>;
    static constexpr int count = sizeof...(Policies);
    template <class... More>
    using with = apply<Registry, typename Append<policies, More...>::type>;
    template <class...> using without = apply<Registry, List<>>;
};
struct Default : Registry<int> {
};
template <int N> struct Unique {
};
template <int N, class... Policies>
struct Test : Default::with<Unique<N>, Policies...> {
};
struct A {
};
template <class T = A> struct Map {
};

struct Added : Test<1>::with<A> {
};
struct Removed : Test<2>::with<Map<>>::without<A> {
};
struct Again : Test<3>::with<A>::without<A>::with<int, A> {
};
struct Derived : Added::with<A>::with<A> {
};
Test<4>::with<A>::with<A> object;
int parameter(Test<5>::with<A>::with<Map<>> *) { return 6; }
template <class T> struct Holder {
    static constexpr int count = T::count;
};

int main()
{
    if (Added::count != 3 || Removed::count != 0 || Again::count != 2)
        return 1;
    if (Derived::count != 5 || object.count != 4)
        return 2;
    if (Holder<Test<6>::with<A>::with<A, A>>::count != 5)
        return 3;
    Test<7>::with<A>::without<A> local;
    if (local.count != 0 || parameter(nullptr) != 6)
        return 4;
    /* (a value's name before a < is compared still) */
    return Test<8>::with<A>::count < 3;
}
