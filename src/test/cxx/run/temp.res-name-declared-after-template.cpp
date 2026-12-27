/* [temp.res]/10: a name in a template's definition that does not depend on its parameters is what the
   definition sees; a namespace, class, class template, alias, variable or enumerator of an inner namespace
   declared after it is not found (std::ranges::__detail after <concepts>'s use of std::__detail) */
namespace s
{
namespace detail
{
template <class T> concept big = sizeof(T) > 1;
}
struct C { static constexpr int v = 1; };
template <class T> struct Ct { static constexpr int v = 2; };
using A = C;
template <class T> using At = Ct<T>;
constexpr int var = 3;
template <class T> constexpr int vart = 4;
enum { en = 5 };
constexpr int fn(int) { return 6; }
namespace r
{
template <class T> concept adl = detail::big<T>;
template <class T> constexpr int each(T)
{
    return C::v * 1000000 + Ct<int>::v * 100000 + A::v * 10000 + At<int>::v * 1000 + var * 100 + vart<int> * 10 + en;
}
template <class T> constexpr int dep(T) { return Ct<T>::v * 100 + At<T>::v * 10 + vart<T>; }
template <class T> constexpr int call(T t) { return fn(t); }
} // namespace r
namespace r
{
namespace detail
{
struct other;
}
struct C { static constexpr int v = 9; };
template <class T> struct Ct { static constexpr int v = 9; };
using A = C;
template <class T> using At = Ct<T>;
constexpr int var = 9;
template <class T> constexpr int vart = 9;
enum { en = 9 };
constexpr int fn(int) { return 9; }
} // namespace r
} // namespace s
static_assert(s::r::adl<int> && !s::r::adl<char>);
static_assert(s::r::each(0) == 1212345);
static_assert(s::r::dep(0) == 224);
static_assert(s::r::call(0) == 6);
int main()
{
    return s::r::each('a') == 1212345 && s::r::dep('a') == 224 && s::r::call(1) == 6 ? 0 : 1;
}
