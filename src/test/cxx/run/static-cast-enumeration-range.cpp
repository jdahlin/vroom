/* cxx-run-flags: -std=c++20 */
// [expr.static.cast]/10, [dcl.enum]/8: a cast to an enumeration without a fixed
// underlying type of a value outside its range is no constant expression: a
// substitution failure as a template argument.
enum E { a, b, c };
enum F : unsigned char { d };
template <class...> using void_t = void;
template <class T, T v> struct constant {};
template <class T, auto V, class = void> constexpr bool valid = false;
template <class T, auto V>
constexpr bool valid<T, V, void_t<constant<T, static_cast<T>(V)>>> = true;
int main()
{
    if (!valid<E, 1> || !valid<E, 3> || valid<E, 4> || valid<E, 100>)
        return 1;
    return !valid<F, 255>;
}
