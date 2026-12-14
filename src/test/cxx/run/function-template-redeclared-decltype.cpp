/* cxx-run-flags: -std=c++20 */
// [temp.over.link]/5: two declarations of a function template whose return
// types are decltype of the same tokens are one template (libstdc++'s
// std::declval is declared twice in <type_traits>).
template <typename T, typename U = T &&> U convert(int);
template <typename T> T convert(long);

template <typename T> auto produce() noexcept -> decltype(convert<T>(0));
template <typename T> auto produce() noexcept -> decltype(convert<T>(0))
{
    return convert<T>(0);
}

using R = decltype(produce<const int &>());
static_assert(__is_same(R, const int &));

template <typename T, typename... A>
concept Constructible = requires { T(produce<A>()...); };
static_assert(Constructible<int, const int &>);

int main()
{
    return 0;
}
