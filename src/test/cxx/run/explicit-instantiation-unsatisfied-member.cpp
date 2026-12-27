/* cxx-run-flags: -std=c++20 */
// [temp.explicit]/12: an explicit instantiation of a class instantiates its
// members whose constraints are satisfied, also those defined outside it.
template <class T, int M> struct P {
    int a() requires(M == 0);
    template <int N> int b(int) requires(M == 0);
    int c();
};
template <class T, int M> int P<T, M>::a() requires(M == 0)
{
    return T::none;
}
template <class T, int M>
template <int N>
int P<T, M>::b(int) requires(M == 0)
{
    return T::none;
}
template <class T, int M> int P<T, M>::c() { return M; }
template struct P<int, 1>;

int main() { return P<int, 1>().c() != 1; }
