// Boost boost/asio/execution/allocator.hpp:225: a static data member
// template of an explicit specialization, defined outside it as a normal
// class's member ([temp.expl.spec]/5), with and without an initializer.
template <typename P = void> struct A;

template <> struct A<void> {
    template <typename E, typename T = int> static constexpr const T v = 1;
    template <typename E, typename T = int> static const T w;
    template <typename E, typename T = int> static const T x;
};

template <typename E, typename T> const T A<void>::v;
template <typename E, typename T> const T A<void>::w = 2;
template <typename E, typename T> const T A<void>::x = 4;

int main()
{
    return (A<void>::v<char> + A<void>::w<char> + A<void>::x<char>) - 7;
}
