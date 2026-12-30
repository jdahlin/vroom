/* [dcl.align]/4: "the strictest" of several alignment-specifiers, each
   depending on the template's parameters */
template <class T, class U, int N>
struct alignas(T) alignas(U) alignas(N) alignas(2) S {
    char c;
};
static_assert(alignof(S<int, double, 32>) == 32);
static_assert(alignof(S<char, char, 0>) == 2);
template <class V, class... T> struct alignas(T...) alignas(V) P {
    char c;
};
static_assert(alignof(P<char, int, double>) == 8);
static_assert(alignof(P<int>) == 4);
template <class T> struct O {
    template <class U> struct alignas(T) alignas(U) I {
        char c;
    };
    template <class U> struct J {
        char before;
        alignas(T) alignas(U) char c;
    };
};
static_assert(alignof(O<int>::I<double>) == 8);
template <class T, int N> int offset()
{
    alignas(T) alignas(N) char here[3] = {};
    return static_cast<int>(reinterpret_cast<unsigned long long>(&here[0]) % N);
}
int main()
{
    O<double>::J<int> j;
    if (reinterpret_cast<char *>(&j.c) - reinterpret_cast<char *>(&j) != 8)
        return 1;
    return offset<int, 64>() + offset<long, 32>();
}
