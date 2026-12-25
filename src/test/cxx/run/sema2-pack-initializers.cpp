/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic]/5: an expansion of one element as the initializer a
   placeholder is deduced from; [dcl.struct.bind]/1: arrays bound by name */
#include <stdio.h>

template <class... A> int one(A... a)
{
    auto x(a...);
    auto y{a...};
    auto z = [w(a...), v{a...}] { return w * v; }();
    return x + y + z;
}

struct Count {
    int n = 0;
    Count(int n) : n(n) {}
    Count(const Count &c) : n(c.n + 1) {}
};

Count from[2] = {1, 2};
auto [first, second] = from;

template <class I, template <class> class O> struct Later;
template <class T> struct Wrapped {
    T value;
};
template <class I, template <class> class O = Wrapped> struct Later {
    O<I> held;
};

template <int X> void checked() noexcept(X > 0) {}

int main()
{
    printf("%d\n", one(3));
    from[0].n = 9;
    printf("%d %d\n", first.n, second.n);
    using Array = Count[2];
    auto [p, q] = Array{5, 6};
    printf("%d %d\n", p.n, q.n);
    Later<int> later{{7}};
    printf("%d\n", later.held.value);
    void (*pointer)() noexcept = checked<1>;
    pointer();
    printf("%d\n", noexcept(pointer()));
    return 0;
}
