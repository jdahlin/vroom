/* vtest suite debug-values: [ext:gnu_statement_expression] a statement
   expression's locals print as from clang's program */
static int sink;

__attribute__((noinline)) static int twice(int n)
{
    int total = 1 + ({
        int inner = n * 2;
        sink += inner; /* STOP */
        inner;
    });

    return total;
}

int main()
{
    return twice(4) == 0;
}
/* PRINT n inner */
