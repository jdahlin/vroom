/* [expr.prim.lambda.closure]/3, [temp.deduct]/8: an invalid expression in
   the trailing-return-type of a generic lambda takes its call operator away
   from the candidates.  Boost.Hana's is_valid */
struct Yes {
    int member[3];
    int number;
};
struct No {
};
template <class F, class A> auto valid(F f, A a, int) -> decltype(f(a), 1);
template <class F, class A> char valid(F, A, ...);
template <class F, class A> constexpr bool is_valid(F, A)
{
    return sizeof(valid(*static_cast<F *>(nullptr), *static_cast<A *>(nullptr),
                        0)) == sizeof(int);
}

int main()
{
    auto cast = [](auto t) -> decltype((void)t.member) {};
    auto functional = [](auto t) -> decltype(void(t.member)) {};
    auto number = [](auto t) -> decltype((int)t.number) { return t.number; };
    auto size = [](auto t) -> decltype(sizeof(t.number)) { return 1; };
    auto named = []<class T>(T t) -> decltype((void)t.member) {};
    if (is_valid(cast, No()) || is_valid(functional, No()) ||
        is_valid(number, No()) || is_valid(size, No()) ||
        is_valid(named, No()))
        return 1;
    if (!is_valid(cast, Yes()) || !is_valid(functional, Yes()) ||
        !is_valid(number, Yes()) || !is_valid(size, Yes()) ||
        !is_valid(named, Yes()))
        return 2;
    return number(Yes{{}, 4}) - 4;
}
