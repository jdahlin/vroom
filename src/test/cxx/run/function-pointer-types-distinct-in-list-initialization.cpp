// A call's prvalue of one function pointer type does not list-initialize an
// object of another ([conv.fctptr]): the SFINAE test of libstdc++'s
// std::variant converting constructor (_Build_FUN) over function pointers.
template <class T> T declval_like();
template <class T> struct Arr {
    T x[1];
};
template <class...> using Void = void;
template <class T, class F, class = void> struct Accepts {
    static constexpr int value = 0;
};
template <class T, class F>
struct Accepts<T, F, Void<decltype(Arr<F>{{declval_like<T>()}})>> {
    static constexpr int value = 1;
};
using A = bool (*)(int &);
using B = bool (*)(unsigned char, int &);
static_assert(Accepts<A, A>::value == 1);
static_assert(Accepts<A, B>::value == 0);
static_assert(Accepts<B, A>::value == 0);
int main()
{
    return Accepts<A, B>::value + Accepts<B, A>::value + Accepts<A, A>::value - 1;
}
