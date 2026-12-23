/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* a closure type, a class without a name, asked whether it is constructible
   from an argument none of its constructors takes */
struct B {
};
template <class T, class U> struct constructible {
    static constexpr bool value = __is_constructible(T, U);
};
auto l = [x = 1](int y) { return x + y; };
static_assert(!constructible<decltype(l), B>::value);
static_assert(!constructible<decltype(l), B &>::value);

int main()
{
    return l(2) != 3;
}
