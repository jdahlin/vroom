/* [expr.new]/1, /5: new (T[n]) with a type-id in parentheses allocates
   as new T[n]; a first bound that is not constant is counted at run time
   (clang: "when type is in parentheses, array cannot have dynamic
   size", a warning). */
template <typename T> int *make() { return new (int[T::value]); }
struct Count { static int value; };
int Count::value = 5;
int main(int argc, char **)
{
    int n = argc + 3;
    int(*rows)[3] = new (int[n][3]);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 3; j++)
            rows[i][j] = i * 3 + j;
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += rows[i][2];
    delete[] rows;
    int *p = make<Count>();
    for (int i = 0; i < Count::value; i++)
        p[i] = i;
    sum += p[4];
    delete[] p;
    int *q = new (int[2]);
    q[1] = 7;
    sum += q[1];
    delete[] q;
    /* argc 1: n 4, rows' last column 2+5+8+11 = 26, then 4 and 7 */
    if (sum != 37)
        return 1;
    return 0;
}
