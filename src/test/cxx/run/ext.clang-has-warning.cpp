/* cxx-run-flags: -std=c++20 */
// [ext:clang_feature_checks]: __has_warning is 1 for a warning group clang has, its name in one string literal or more:
// libc++ turns -Winvalid-specialization off around its own specializations only where it is
#define TEXT(...) #__VA_ARGS__
#define EXPANDED_TEXT(...) TEXT(__VA_ARGS__)
#define IGNORED(group) _Pragma(EXPANDED_TEXT(clang diagnostic ignored group))
template <class...> struct [[clang::__no_specializations__("do not")]] Common;
#pragma clang diagnostic push
#if __has_warning("-Winvalid-specialization")
IGNORED("-Winvalid-specialization")
#endif
template <> struct Common<> {};
template <class T> struct Common<T> { using type = T; };
#pragma clang diagnostic pop

#if !__has_warning("-Wunused") || !__has_warning("-Wall") || !__has_warning("-Wformat=2") || !__has_warning("-Wun" "used")
#error a group that is had
#endif
#if __has_warning("-Wzork") || __has_warning("-Wno-unused") || __has_warning("-Werror") || __has_warning("-W")
#error no group
#endif

int main()
{
    Common<int>::type x = 0;
    return x;
}
