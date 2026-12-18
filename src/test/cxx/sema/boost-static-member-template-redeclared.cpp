// Boost boost/asio/execution/allocator.hpp:225: a constexpr (so inline)
// static data member template defined in its class, redeclared outside it
// without an initializer ([depr.static.constexpr]).
// EXPECT: pass
struct A {
    template <typename E, typename T = int>
    static constexpr const T v = 1;
};

template <typename E, typename T> const T A::v;

int main()
{
    return A::v<char> - 1;
}
