// trivial: a block parameter whose operands are one value (or itself) is that
// value: k, unchanged around the loop, is not a loop parameter.
// ROW: trivial
// COUNT: f: ^b\d+\(.*: 1
int f(int n, int k)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += k;
    return s;
}
