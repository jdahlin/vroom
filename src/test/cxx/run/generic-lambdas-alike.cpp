//% flags -std=c++20
/* [abi:closure-types]: lambdas of one function with the same template head
   and parameters are told apart by a number, in every instance; the two of
   an instantiated function had one symbol (libc++'s mdspan mappings) */
template <int...> struct Sequence {};

template <class T> int plain(T a)
{
    return [&]<int... P>(Sequence<P...>) { return ((a > P) && ...); }(
               Sequence<0, 1>()) +
           2 * [&]<int... P>(Sequence<P...>) { return ((a < P) && ...); }(
                   Sequence<0, 1>());
}
template <class T> struct Made {
    int value = 0;
    Made(T a)
    {
        [&]<int... P>(Sequence<P...>) { value += ((a + P) + ...); }(
            Sequence<0, 1>());
        [&]<int... P>(Sequence<P...>) { value *= ((a + P) * ...); }(
            Sequence<0, 1>());
    }
    template <class U> int member(U u)
    {
        auto one = [&]<class V>(V v) { return u + v; };
        auto two = [&]<class V>(V v) { return u - v; };
        auto three = [&](auto v) { return u * v; };
        auto four = [&](auto v) { return u / v; };
        return one(2) + 100 * two(2) + 10000 * three(2) + 1000000 * four(2);
    }
};

int main()
{
    if (plain(2) != 1 || plain(-1) != 2 || plain(1L) != 0)
        return 1;
    Made<int> made(3);
    if (made.value != 7 * 12)
        return 2;
    if (made.member(6) != 8 + 400 + 120000 + 3000000)
        return 3;
    return 0;
}
