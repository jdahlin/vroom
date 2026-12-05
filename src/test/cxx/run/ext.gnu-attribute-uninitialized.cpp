// [ext.clang] __attribute__((uninitialized)) on a local variable (clang's
// OptionUtils.cpp): accepted; the variable is written before it is read.
int fill(int *p, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = i * 2;
    return n;
}
int main()
{
    int buffer[8] __attribute__((uninitialized));
    int n = fill(buffer, 8);
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += buffer[i];
    return sum == 56 ? 0 : 1;
}
