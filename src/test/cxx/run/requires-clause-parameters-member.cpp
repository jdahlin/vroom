/* cxx-run-flags: -std=c++20 */
// [basic.scope.param]/1: the parameters of a member function are in scope in
// its trailing requires-clause, so `t < u` there is a comparison and not the
// start of a template-argument-list (libstdc++'s <compare> _Synth3way).
template <typename T> concept Testable = true;

struct Synth {
    template <typename T, typename U>
    constexpr int operator()(const T &t, const U &u) const
        requires requires { { t < u } -> Testable; }
    {
        return t < u ? 1 : 0;
    }
};

template <typename T, typename U>
constexpr int free_function(const T &t, const U &u)
    requires requires { { t < u } -> Testable; }
{
    return t < u ? 1 : 0;
}

int main()
{
    if (Synth{}(1, 2) != 1)
        return 1;
    if (free_function(2, 1) != 0)
        return 2;
    return 0;
}
