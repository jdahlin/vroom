//% flags -std=c++20
/* [over.match.viable]: a const array for a parameter that is a reference to
   one not const: no viable function, said without stopping the compile
   (Skia's SkSpan of a std::array) */
template <class T> struct Span {
    template <unsigned long N> constexpr Span(T (&array)[N]) : n(N) {}
    unsigned long n;
};
struct Three {
    constexpr Three(int (&)[3]) {}
};

static_assert(!__is_constructible(Three, const int (&)[3]));
static_assert(!__is_constructible(Three, volatile int (&)[3]));
static_assert(__is_constructible(Three, int (&)[3]));
static_assert(__is_constructible(Span<const int>, const int (&)[3]));

int main()
{
    int a[3] = {};
    Three made(a);
    return Span<int>(a).n != 3;
}
