/* [abi:expressions]: a variable template's specialization in a return type,
   named where the function's own scope does not see it: in the namespace of
   the alias template that writes it, or in a base class (libstdc++'s
   path::operator= and allocator_traits::construct) */
/* cxx-run-flags: -std=c++17 */
template <bool B, class T = void> struct en {};
template <class T> struct en<true, T> { using type = T; };
template <bool B, class T = void> using en_t = typename en<B, T>::type;

namespace detail
{
template <class T> inline constexpr bool is_source = true;
template <> inline constexpr bool is_source<void *> = false;
template <class T> using Require = en_t<is_source<T>, int>;
template <class T, class U>
using Both = en_t<is_source<T> && is_source<U>, int>;
} // namespace detail

struct Path {
    template <class T> detail::Require<T> assign(T) { return 1; }
    template <class T, class U> detail::Both<T, U> both(T, U) { return 2; }
};

struct TraitsBase {
    template <class A, class T, class... X>
    static constexpr bool can = sizeof(T) >= sizeof...(X);
};
template <class A> struct Traits : TraitsBase {
    template <class T, class... X>
    static en_t<can<A, T, X...>, int> construct(T, X...) { return 3; }
};

int main()
{
    return !(Path().assign(1) == 1 && Path().both('a', 1) == 2 &&
             Traits<char>::construct(1, 'a') == 3);
}
