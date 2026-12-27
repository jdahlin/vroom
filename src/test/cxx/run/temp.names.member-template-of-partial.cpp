// [temp.names]/3: a static member function template that only a partial
// specialization declares, named without a call: what follows the '>' ends
// the expression, so the '<' is no operator (libjxl's METHOD_TO_C_CALLBACK)
extern "C" int printf(const char *, ...);

template <class T> struct Callback;
template <class T, class R, class... A>
struct Callback<R (T::*)(A...) const> {
    template <R (T::*Method)(A...) const> static R call(void *object, A... a)
    {
        return (static_cast<const T *>(object)->*Method)(a...);
    }
};

#define CALLBACK(method) ::Callback<decltype(method)>::call<method>

struct Pair {
    void *object;
    int (*first)(void *, int);
    int (*second)(void *, int);
};

struct Source {
    int base;
    int plus(int x) const { return base + x; }
    Pair both()
    {
        return Pair{this, CALLBACK(&Source::plus), CALLBACK(&Source::times)};
    }
    int times(int x) const { return base * x; }
};

struct Limit {
    static constexpr int low = 3;
};

int main()
{
    Source source{5};
    Pair p = source.both();
    int (*alone)(void *, int) = CALLBACK(&Source::times);
    int (*parenthesized)(void *, int) = (CALLBACK(&Source::plus));
    printf("%d %d %d %d\n", p.first(p.object, 2), p.second(p.object, 2),
           alone(&source, 3), parenthesized(&source, 3));
    int x = 2;
    printf("%d %d\n", Limit::low < x, (Limit::low < x) > -1);
}
