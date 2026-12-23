/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.partial]: an array bound that is another template's parameter
   deduces a non-type parameter of another integral type than size_t, so
   char[N] is more specialized than T[N] with int N */
template <class T, class = void> struct S {
    static constexpr int value = 0;
};
template <int N> struct S<char[N]> {
    static constexpr int value = 1;
};
template <class T, int N> struct S<T[N]> {
    static constexpr int value = 3;
};

template <int N> constexpr int pick(char (&)[N])
{
    return 1;
}
template <class T, int N> constexpr int pick(T (&)[N])
{
    return 3;
}

int main()
{
    char a[3];
    int b[2];
    if (S<char[3]>::value != 1 || S<int[2]>::value != 3)
        return 1;
    if (pick(a) != 1 || pick(b) != 3)
        return 2;
    return 0;
}
