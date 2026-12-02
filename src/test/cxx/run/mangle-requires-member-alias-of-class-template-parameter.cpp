/* cxx-run-flags: -std=c++20 */
/* [abi:expressions]: a trailing requires-clause of a member of a class template naming a member alias declared as a lone template parameter (using B = V;): clang mangles it as that parameter, T_ (libc++ transform_view::__iterator::_Base). */
template <class T> concept Fwd = requires(T t) { ++t; };
template <class T> concept Bidi = Fwd<T> && requires(T t) { --t; };
template <class V>
struct View {
  using Base = V;
  template <bool C> struct It {
    using B = V;
    int cur;
    It &operator--() requires Bidi<B> { --cur; return *this; }
  };
};
int main() { View<int*>::It<false> i{3}; --i; return i.cur - 2; }
