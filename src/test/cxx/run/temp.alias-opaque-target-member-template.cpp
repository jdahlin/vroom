/* [temp.alias]/2, [temp.names]/2: an alias of an alias template's
   specialization whose target the parser cannot follow (typename
   Flat<Ts...>::type) is not dependent: AB::Without<B> names its member alias
   template, < opens its arguments (V8's
   JSTransitionableReceiver::Without<JSProxy> in lookup.cc) */
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
template <class... Ts> struct U {
  template <class W> using Without = int;
};
template <class... Ts> struct Flat;
template <class T, class... Ts> struct Flat<T, Ts...> { using type = U<T, Ts...>; };
template <class... Ts> using UnionOf = typename Flat<Ts...>::type;
struct A; struct B;
using AB = UnionOf<A, B>;
static_assert(same<AB::Without<B>, int>);
int f(int x) { return x < 1, x > 2; }
int main() { return f(0); }
