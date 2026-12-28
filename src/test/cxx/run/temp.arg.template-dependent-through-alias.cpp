/* [temp.alias]/2, [temp.arg.template]/1: an alias template that hands its
   template template-parameter to a function template, given T::template X of
   a dependent T: still dependent, not invalid (libc++'s _IsValidExpansion in
   __test_iter_concept, on the way of every <algorithm>). */
struct yes {
    static constexpr int value = 1;
};
struct no {
    static constexpr int value = 0;
};
template <template <class...> class T, class... A, class = T<A...>>
yes expansion(int);
template <template <class...> class, class...> no expansion(...);
template <template <class...> class T, class... A>
using is_valid = decltype(expansion<T, A...>(0));

struct tester {
    template <class I> using apply = typename I::category;
};
template <class I, class Tester>
struct test : is_valid<Tester::template apply, I>, Tester {};
struct iterator {
    using category = int;
};
int main()
{
    return test<iterator, tester>::value * 2 + test<int *, tester>::value - 2;
}
