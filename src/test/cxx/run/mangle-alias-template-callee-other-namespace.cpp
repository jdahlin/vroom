// [abi:mangle.expression]: a function template whose return type names, through
// an alias template of another namespace, a call of a function template with
// explicit arguments (googletest's ContainsRegex and internal::StringType)
namespace std
{
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class T, class... A>
inline constexpr bool is_constructible_v = __is_constructible(T, A...);
struct string {
    string(const char *) {}
};
} // namespace std

namespace ns
{
namespace internal
{
struct RE {
    RE(const std::string &) {}
};
template <class T>
extern std::enable_if_t<std::is_constructible_v<std::string, T>, std::string>
ResolveAsString(const void *);
template <typename T>
using StringType = decltype(ResolveAsString<T>(nullptr));
} // namespace internal

inline int ContainsRegex(const internal::RE *)
{
    return 0;
}
template <typename T = std::string>
std::enable_if_t<std::is_constructible_v<internal::RE, internal::StringType<T>>,
                 int>
ContainsRegex(const T &regex)
{
    (void)regex;
    return 1;
}
inline int use(const char *r)
{
    return ContainsRegex(r);
}
} // namespace ns

int main()
{
    return ns::use("x") - 1;
}
