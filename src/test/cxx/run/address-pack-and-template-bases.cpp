// [temp.arg.nontype]/2 for the elements of an `auto...` pack of function
// addresses, and [temp.local]/1: two bases that are specializations of one
// class template, call<f1> and call<f2>, whose injected-class-names name
// that template in `using call<Vs>::operator()...` (libc++'s overload<>).
static int f1(int x)
{
    return x + 1;
}
static long f2(long x, int y)
{
    return x + y;
}

template <auto c>
struct call {
    template <class... A>
    static auto operator()(A &&...a) -> decltype(c(a...))
    {
        return c(a...);
    }
};

template <auto... Vs, class... Ts>
auto run(Ts &&...args)
{
    struct overloads : call<Vs>... {
        using call<Vs>::operator()...;
    };
    return overloads{}(args...);
}

template <class T>
struct tag {
    int g();
};
struct two : tag<int>, tag<long> {
    tag<char> z;
};

int main()
{
    int a = 4;
    long b = run<f1, f2>(a);
    long c = run<f1, f2>(10L, 5);
    two t;
    (void)t;
    return b == 5 && c == 15 ? 0 : 1;
}
