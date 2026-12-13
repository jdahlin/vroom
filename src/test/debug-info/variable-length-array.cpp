/* vtest suite debug-values: [ext:clang_vla] a variable length array prints as
   from clang's program */
static int sink;

__attribute__((noinline)) static int fill(int n)
{
    int run[n];

    for (int i = 0; i < n; i++)
        run[i] = i * 3;
    sink += run[n - 1]; /* STOP */
    return run[0];
}

int main()
{
    return fill(4);
}
/* PRINT n run[1] run[3] */
