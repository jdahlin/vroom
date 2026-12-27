/* [dcl.type.simple]/1 with [basic.lookup.qual]/1: a qualified type-name that
   is a cv-qualified typedef-name keeps its qualifiers, through a namespace, a
   class and a dependent member type */
namespace N {
using CI = const int;
using VI = volatile int;
using CVI = const volatile int;
} // namespace N
struct K {
  using CL = const long;
};
template <class T> struct Holder {
  using type = const T;
};
template <class T> struct IsConst {
  static constexpr bool value = false;
};
template <class T> struct IsConst<const T> {
  static constexpr bool value = true;
};
template <class T> struct IsVolatile {
  static constexpr bool value = false;
};
template <class T> struct IsVolatile<volatile T> {
  static constexpr bool value = true;
};
template <class T> struct IsConst<const volatile T> {
  static constexpr bool value = true;
};
static_assert(IsConst<N::CI>::value && !IsVolatile<N::CI>::value);
static_assert(IsVolatile<N::VI>::value && !IsConst<N::VI>::value);
static_assert(IsConst<N::CVI>::value);
static_assert(IsConst<K::CL>::value);
static_assert(IsConst<Holder<int>::type>::value);
template <class T> int dependent() {
  typename Holder<T>::type v = 3;
  return v;
}
int main() {
  N::CI a = 4;
  K::CL b = 5;
  return dependent<int>() + a + b == 12 ? 0 : 1;
}
