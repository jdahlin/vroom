/* [temp.alias], [abi:expressions]: a function template whose return type
   names an alias template's specialization whose argument is another
   alias specialization used as a qualifier (C::value, boost::mp11::mp_if
   nested: boost parameter's keyword::operator=) is mangled. */
namespace detail {
template <bool C, class T, class... E> struct impl {};
template <class T, class... E> struct impl<true, T, E...> { using type = T; };
} // namespace detail
struct yes { static const bool value = true; };
template <class C, class T, class E>
using mp_if = typename detail::impl<static_cast<bool>(C::value), T, E>::type;
template <class T> struct sc { using type = char; };
template <class T> struct D { static const bool value = true; };
template <class T> typename mp_if<mp_if<D<T>, yes, yes>, sc<T>, sc<T> >::type g(T) { return 7; }
int main() { return g(1) == 7 ? 0 : 1; }
