/* cxx-run-vflags: -fvir-cxx=only */
/* [stmt.goto], [stmt.dcl]/3: labels and static variables in one function,
   built directly: the static is initialized once however it is reached */
extern "C" int printf(const char *, ...);

static int calls;
static int next()
{
    return ++calls;
}

static int count(int n)
{
    int sum = 0;
again:
    static int first = next();
    static int plain;
    plain++;
    sum += first;
    if (n-- > 0)
        goto again;
    return sum * 100 + plain;
}

int main()
{
    printf("%d ", count(3));
    printf("%d %d\n", count(0), calls);
    return 0;
}
