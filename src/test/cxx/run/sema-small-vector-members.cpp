/* [ext:gnu_vector_size], [impl.clang] SysV's classes: a vector of 1, 2 or 4 bytes
   in a class is passed and returned as an integer */
/* cxx-run-flags: -std=c++20 */
template <class T, int N> struct Lanes {
    T __attribute__((vector_size(sizeof(T) * N))) data;
};
struct Mixed {
    int first;
    short __attribute__((vector_size(4))) pair;
    float last;
};
template <class T, int N> [[gnu::noinline]] Lanes<T, N> filled(T value)
{
    Lanes<T, N> made;
    for (int i = 0; i < N; i++)
        made.data[i] = value + i;
    return made;
}
template <class T, int N> [[gnu::noinline]] T last(int, Lanes<T, N> of, int i)
{
    return of.data[i];
}
[[gnu::noinline]] Mixed turned(Mixed m)
{
    return {m.first + 1, m.pair + m.pair, m.last * 2};
}
template <class T, int N> bool same()
{
    return last<T, N>(0, filled<T, N>(3), N - 1) == 3 + N - 1;
}
int main()
{
    if (!same<char, 1>() || !same<char, 2>() || !same<char, 4>())
        return 1;
    if (!same<short, 1>() || !same<short, 2>() || !same<int, 1>() ||
        !same<float, 1>())
        return 2;
    Mixed m = turned({1, {2, 3}, 4});
    if (m.first != 2 || m.pair[0] != 4 || m.pair[1] != 6 || m.last != 8)
        return 3;
    return 0;
}
