/* [dcl.type.auto.deduct]/4 with [ext:clang_vla]: auto& binds to a
   variable length array, which keeps its bound (sizeof is read at run time) */
int sum(int n)
{
    int a[n];
    for (int i = 0; i < n; i++)
        a[i] = i + 1;
    auto &r = a;
    const auto &c = a;
    int s = 0;
    for (int i = 0; i < n; i++)
        s += r[i] + c[i];
    return s + static_cast<int>(sizeof r / sizeof r[0]);
}
int main()
{
    if (sum(4) != 24)
        return 1;
    return 0;
}
