#ifndef LIBRARY_H
#define LIBRARY_H
namespace std {
using size_t = decltype(sizeof 0);
class source_location {
    struct __impl { const char *_M_file_name; const char *_M_function_name; unsigned _M_line, _M_column; };
    const __impl *impl = nullptr;
  public:
    static consteval source_location current(decltype(__builtin_source_location()) p = __builtin_source_location()) noexcept
    { source_location made; made.impl = static_cast<const __impl *>(p); return made; }
    constexpr const char *function_name() const noexcept { return impl->_M_function_name; }
};
template <class T> struct tuple_size;
template <size_t I, class T> struct tuple_element;
template <class A, class B> struct pair { A first; B second; };
template <class A, class B> struct tuple_size<pair<A, B>> { static constexpr size_t value = 2; };
template <class A, class B> struct tuple_element<0, pair<A, B>> { using type = A; };
template <class A, class B> struct tuple_element<1, pair<A, B>> { using type = B; };
template <size_t I, class A, class B> constexpr auto &&get(pair<A, B> &&p) {
    if constexpr (I == 0) return static_cast<A &&>(p.first); else return static_cast<B &&>(p.second);
}
}
#endif
