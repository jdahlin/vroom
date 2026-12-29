/* cxx-run-flags: -std=c++20 */
/* [temp.arg.template]/3: V::template xxx as a template template-argument
   is matched with its parameter once V is known: a deduction failure where
   it does not match (Boost.Mpl's BOOST_MPL_HAS_XXX_TEMPLATE_DEF) */
template <class T> struct W {};
template <template <class> class V> struct S1 {};
template <template <class, class> class V> struct S2 {};
struct no { char c[2]; };
template <class V> no test(...);
template <class V> char test(W<V> const volatile *, S1<V::template xxx> * = 0);
template <class V> char test(W<V> const volatile *, S2<V::template xxx> * = 0);
struct A { template <class> struct xxx {}; };
struct B { template <class, class> struct xxx {}; };
struct C { };
struct D { typedef int xxx; };
static_assert(sizeof(test<A>(0)) == 1);
static_assert(sizeof(test<B>(0)) == 1);
static_assert(sizeof(test<C>(0)) == 2);
static_assert(sizeof(test<D>(0)) == 2);
int main() {}
