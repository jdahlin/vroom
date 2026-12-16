/* [temp.class.spec.match]: a constrained partial specialization matched while a class template's
   instantiation is being defined looks its type-constraint up from its own namespace (libstdc++'s
   indirectly_readable_traits<_Tp> from a member alias of a class template) */
template <class T, class U> inline constexpr bool same_v = false;
template <class T> inline constexpr bool same_v<T, T> = true;
template <class T> inline constexpr bool obj_v = true;
namespace std {
  namespace __detail {
    template <typename> struct __cond_value_type { };
    template <typename _Tp> requires obj_v<_Tp> struct __cond_value_type<_Tp> { using value_type = _Tp; };
    template <typename _Tp> concept __has_member_value_type = requires { typename _Tp::value_type; };
  }
  template <typename> struct irt { };
  template <typename _Tp> struct irt<_Tp*> : __detail::__cond_value_type<_Tp> { };
  template <__detail::__has_member_value_type _Tp> struct irt<_Tp> : __detail::__cond_value_type<typename _Tp::value_type> { };
}
template <class T> struct H { using c = typename std::irt<T>::value_type; };
int main()
{
    H<int *>::c v = 3;
    if (v != 3)
        return 1;
    return 0;
}
