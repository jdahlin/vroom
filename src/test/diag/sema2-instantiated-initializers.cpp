/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.inst]: a failed initializer in an instantiated body leaves its
   variable declared: the statements after it are analysed; [expr.prim.fold],
   [expr.new]/8 */
template <class T> void body()
{
    T *first = 1;
    T *second = 2;
    first = second;
    {
        T *third = 3;
    }
    T().member;
}
template void body<int>();

template <int... N> void empty_fold()
{
    int none = (N, ...);
    bool compared = (N < ...);
}
template void empty_fold<>();
template void empty_fold<1, 2, 3>();

int *too_large = new int[1ull << 62];
