/* [abi:closure-types]: a closure in the initializer of a variable template, or
   of a class template's or a constexpr static member, is the variable's; not
   one of the function whose use instantiates it, whose own keep their
   numbers */
#include <stdio.h>

static int calls;
static int next() { return ++calls; }

template <class T> inline auto variable = [](T n) { return n + 1; };
template <class T> auto nested = [](T n) { return [=] { return n + 2; }; };
template <class T> static auto partial = 1;
template <class T> static auto partial<T *> = [](T n) { return n + 3; };
template <class T> inline int called = [](T n) { return n + next(); }(10);

struct Plain {
    static constexpr auto constant = [](int n) { return n + 4; };
    static inline auto second = [](int n) { return n + 5; };
};
template <class T> struct Templated {
    static inline auto closure = [](T n) { return n + 7; };
};
template <class T> struct Initialized {
    static inline int value = [](T n) { return n + next(); }(20);
};

int main()
{
    auto first = [](int n) { return n + 100; };
    auto second = [](int n) { return n + 200; };
    auto third = [] { return 300; };
    auto within = [&] { return first(0) + variable<short>(0); };
    printf("%d %ld\n", variable<int>(0), variable<long>(0));
    printf("%d %ld\n", nested<int>(0)(), nested<long>(1)());
    printf("%d %d\n", partial<int *>(0), partial<char *>(1));
    printf("%d %d\n", Plain::constant(0), Plain::second(0));
    printf("%d %ld\n", Templated<int>::closure(0), Templated<long>::closure(1));
    printf("%d %d %d %d\n", first(0), second(0), third(), within());
    printf("%d\n", called<int> + Initialized<int>::value);
    return 0;
}
