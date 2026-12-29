//% flags -std=c++26
/* P0847R7 and [expr.prim.lambda.capture]/12: what a lambda with an explicit
   object parameter captures, at compile time and at run time (libc++'s
   concat_view) */
struct Value {
    int k;
    constexpr int get() const { return k; }
};
constexpr int by_reference()
{
    Value v{5};
    auto f = [&v](this auto &&self) { return v.get(); };
    v.k = 6;
    return f();
}
static_assert(by_reference() == 6);

template <class F> constexpr long at_index(int index, F &&f)
{
    return [&f, &index]<int I>(this auto &&self) {
        if (I == index)
            return f.template operator()<I>();
        if constexpr (I < 3)
            return self.template operator()<I + 1>();
        return -1L;
    }.template operator()<0>();
}
constexpr long nested(int one, int other)
{
    long scale = 10;
    return at_index(one, [&]<int A>() -> long {
        return at_index(other,
                        [&]<int B>() -> long { return A * scale + B; });
    });
}
static_assert(nested(2, 3) == 23);

/* an unnamed one: the captures are read through it all the same */
constexpr int unnamed(int k)
{
    int more = 1;
    auto copies = [=](this auto, int j) { return k + j; };
    auto refers = [&more](this auto &&) { return more; };
    more = 2;
    return copies(3) * 10 + refers();
}
static_assert(unnamed(4) == 72);

int main(int argc, char **)
{
    if (by_reference() != 6 || nested(argc + 1, 3) != 23)
        return 1;
    return unnamed(argc + 3) != 72;
}
