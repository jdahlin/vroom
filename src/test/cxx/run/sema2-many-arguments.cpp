/* [implimits] and past them: __builtin_invoke takes any number of arguments, and
   a call of 600 has more operands than most tables of the back end hold */
/* cxx-run-flags: -std=c++20 */
template <class T, T... I> struct List {};
template <int N> using Make = __make_integer_seq<List, int, N>;
template <class... T> int sum(T &...a) { return (0 + ... + a); }
template <class... A> int invoked(A &&...a)
{
    return __builtin_invoke(static_cast<A &&>(a)...);
}
template <int... I> int call(List<int, I...>, int *values)
{
    auto f = [](auto &...a) { return sum(a...); };
    return invoked(f, values[I]...);
}
int main()
{
    static int values[600];
    for (int i = 0; i < 600; i++)
        values[i] = i;
    if (call(Make<256>(), values) != 256 * 255 / 2)
        return 1;
    if (call(Make<600>(), values) != 600 * 599 / 2)
        return 2;
    return 0;
}
