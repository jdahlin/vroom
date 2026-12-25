/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.alias]/3, [temp.deduct]/8: a non-type default argument of an alias
// template that the type does not keep is substituted when deducing: the
// standard library's tuple_size<const T> matches only a tuple-like T
namespace std {
using size_t = decltype(sizeof 0);
template <class T> struct tuple_size;
template <class T, class U> struct is_same { static constexpr bool value = false; };
template <class T> struct is_same<T, T> { static constexpr bool value = true; };
template <class T> struct remove_cv { using type = T; };
template <class T> struct remove_cv<const T> { using type = T; };
template <bool B> struct enable_if {};
template <> struct enable_if<true> { using type = void; };
template <class T, class U = typename remove_cv<T>::type,
          class = typename enable_if<is_same<T, U>::value>::type, size_t = tuple_size<T>::value>
using has_size = T;
template <class T> struct tuple_size<const has_size<T>> : public tuple_size<T> {};
template <size_t I, class T> struct tuple_element;
}
struct P { int a, b; };
P list[2] = {{1, 2}, {3, 4}};
int main() { int s = 0; for (const auto [i, w] : list) s += i * w; return s - 14; }
