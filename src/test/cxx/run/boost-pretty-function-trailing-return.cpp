// Boost url/grammar/detail/ci_string.hpp: __PRETTY_FUNCTION__ in a function
// template with a trailing return type prints the type as written
// ([ext:clang]).
template<class T> struct is_big { static const bool value = sizeof(T) > 4; };
template<bool C, class T> struct enable_if { };
template<class T> struct enable_if<true, T> { typedef T type; };

template<class S0, class S1>
auto f(S0 const&, S1 const&) -> typename enable_if<!is_big<S0>::value || !is_big<S1>::value, const char*>::type
{
    return __PRETTY_FUNCTION__;
}

struct A {};

int main()
{
    A a;
    const char* p = f(a, a);
    const char* want = "typename enable_if<!is_big<S0>::value || !is_big<S1>::value, const char *>::type f(const S0 &, const S1 &) [S0 = A, S1 = A]";
    for (int i = 0; ; i++) {
        if (p[i] != want[i])
            return 1;
        if (!p[i])
            return 0;
    }
}
