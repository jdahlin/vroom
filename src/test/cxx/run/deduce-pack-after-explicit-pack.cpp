// [temp.arg.explicit]/9, [temp.deduct.call]/1: explicit arguments fill the
// first template parameter pack; the function parameter pack deduces the
// second (libc++'s overload<A, B>(args...)).
template <auto... Vs, class... Ts>
int run(Ts &&...args)
{
    return (0 + ... + static_cast<int>(args)) + static_cast<int>(sizeof...(Vs)) * 100 +
           static_cast<int>(sizeof...(Ts)) * 1000;
}

int main()
{
    int a = 1;
    int r = run<5, 6>(a, 2, 3L);
    return r == 3206 ? 0 : 1;
}
