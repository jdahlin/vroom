/* cxx-run-flags: -std=c++20 -fno-exceptions */
/* [temp.names]/3: a member template of a decltype's type, before any
   operator, and a < that compares a member no template is named by */
extern "C" int printf(const char *, ...);

struct A {
    template <int N> static constexpr int value = N;
    template <class T> static constexpr bool small = sizeof(T) == 1;
} a;
struct B {
    int size = 1;
    static constexpr int value = 1;
} b;
template <int N> struct number {
    static constexpr int n = N;
};

template <class U> int chosen(U)
{
    if constexpr (decltype(a)::small<U> && true)
        return 1;
    return 2;
}

int selected(int s)
{
    using T = decltype(a);
    switch (s) {
    case T::value<1>:
        return 10;
    case T::value<2>:
        return 20;
    }
    return 0;
}

int main()
{
    using T = decltype(a);
    bool yes = true;
    int one = 1, three = 3;
    printf("%d %d %d %d\n", T::value<3> + 1, T::value<3> * 2,
           T::value<3> == 1, T::value<T::value<3>>);
    printf("%d %d %d\n", T::small<char> && yes, T::small<int> || yes,
           T::small<int> ? 1 : 2);
    printf("%d %d\n", number<T::value<3>>::n, number<T::value<3> + 1>::n);
    printf("%d %d %d\n", chosen('a'), chosen(1), selected(2));
    using V = decltype(b);
    printf("%d %d\n", V::value<three && three> one,
           b.value<three && three> three);
    /* (m < a) || (b > -c), whatever A's value is */
    printf("%d %d %d\n", V::value<three || one> - three,
           V::value<one && one> - three, V::value<one || one> !three);
    printf("%d %d\n", T::small<const int &> + one, T::value<(1 || 0)> - 5);
}
