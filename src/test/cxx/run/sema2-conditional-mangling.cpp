/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:expressions] qu: a conditional in a function template's signature,
   the omitted form's condition and comparisons; the symbols are clang's */
template <class T> auto lvalue(T t) -> decltype(true ? t : t)
{
    static T kept;
    kept = t;
    return kept;
}
template <class T> int either(T, decltype(T() ? T() : 0) *)
{
    return 1;
}
template <int N> struct S {
};
template <int N> int chosen(S<(N ? 1 : 2)>)
{
    return N;
}
template <class T> int sized(S<sizeof(true ? T() : 1L)>)
{
    return 2;
}
template <class T> int compared(T p, decltype(p == nullptr) *)
{
    return p != nullptr;
}

int main()
{
    int x = 4;
    return lvalue(x) + either(1, nullptr) + chosen<1>(S<1>()) +
           sized<int>(S<sizeof(int() + 1L)>()) + compared(&x, nullptr) - 9;
}
