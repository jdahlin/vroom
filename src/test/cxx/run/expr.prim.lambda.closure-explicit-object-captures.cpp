/* cxx-run-flags: -std=c++23 */
// P0847R7, [expr.prim.lambda.capture]: the captures of a lambda with an explicit object parameter are the members of
// that parameter: of a copy of the closure, of a reference to it, of a class derived from it
struct Overloads {
    int values[4];
    template <class F> int invoke(F f) { return f.template operator()<1>(); }
    int sum()
    {
        return invoke([&]<unsigned long from>() -> int {
            return [&]<unsigned long at, unsigned long end>(this auto &&self) -> int {
                if constexpr (at < end)
                    return values[at] + self.template operator()<at + 1, end>();
                return 0;
            }.template operator()<from, 4>();
        });
    }
};
template <class F> struct Derived : F {
    int own = 100;
};
template <class F> Derived(F) -> Derived<F>;

static int fibonacci(int n)
{
    int one = 1;
    auto f = [one, &n](this auto self, int k) -> int { return k < 2 ? one + n - n : self(k - 1) + self(k - 2); };
    return f(n);
}
static int counts()
{
    auto next = [n = 0](this auto &self) { return ++n; };
    auto copy = [n = 0](this auto self) { return ++n; };
    next();
    copy();
    return next() * 10 + copy();
}
template <class T> constexpr bool is_const = false;
template <class T> constexpr bool is_const<const T &> = true;

int main()
{
    Overloads o{{1, 2, 3, 4}};
    int x = 7;
    Derived derived{[x](this const auto &self) { return x + self.own; }};
    const auto reads = [x](this auto &&self) { return is_const<decltype((x))>; };
    auto writes = [x](this auto &&self) { return is_const<decltype((x))>; };
    auto nested = [x](this auto self) { return [&] { return x++ + x; }(); };
    bool right = o.sum() == 9 && fibonacci(6) == 13 && counts() == 21 && derived() == 107 && reads() && !writes() &&
                 nested() == 15;
    return right ? 0 : 1;
}
