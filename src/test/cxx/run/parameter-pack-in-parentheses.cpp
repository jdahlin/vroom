/* cxx-run-flags: -std=c++20 */
/* A parameter pack's declarator-id in parentheses: int(...pack)[N] is a
   pack of int[N] parameters. */
template <typename... T> auto count_types()
{
    using P = int (*)(int(...pack)[sizeof(T)]);
    return P();
}

int main()
{
    using Two = decltype(count_types<char, short>());
    using Expect = int (*)(int *, int *);
    Two p = nullptr;
    Expect q = p;
    return q != nullptr;
}
