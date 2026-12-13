/* cxx-run-flags: -std=c++20 */
/* cxx-run-vflags: -fvir-cxx=only */
/* the C lowering: the declarations under a label are no Block */
static int run(bool flag)
{
    int r = 1;
    if (flag)
        label:
        int x = 2, y = r += 3;
    return r;
}

int main()
{
    return run(true) == 4 && run(false) == 1 ? 0 : 1;
}
