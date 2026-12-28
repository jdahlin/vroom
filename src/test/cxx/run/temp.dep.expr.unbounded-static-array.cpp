// cxx-run-flags: -std=c++23
// [temp.dep.expr]/3: a static data member of the current instantiation that
// is an array of unknown bound is type-dependent, whatever its elements are:
// sizeof of it is the instantiation's (Boost.Unordered's prime_fmod_size)
extern "C" int printf(const char *, ...);
using size = decltype(sizeof 0);

template <class = void> struct primes {
    constexpr static size const sizes[] = {13ul, 29ul, 53ul};
    constexpr static size const count = sizeof(sizes) / sizeof(sizes[0]);
    template <size I, size N = sizes[I]> static size position(size h)
    {
        return h % N;
    }
    constexpr static size (*positions[])(size) = {
        position<0, sizes[0]>, position<1, sizes[1]>, position<2>};
    static size index(size n)
    {
        size i = 0;
        for (; i < count - 1; ++i)
            if (sizes[i] >= n)
                break;
        return i;
    }
    static size at(size h, size i) { return positions[i](h); }
};
static_assert(primes<>::count == 3);

struct user : primes<> {
    static size go(size h) { return at(h, index(h)) + count; }
};

int main()
{
    printf("%d %d %d\n", (int)user::go(20), (int)primes<>::at(100, 2),
           (int)primes<>::count);
}
