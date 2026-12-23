/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.new]/22: a new array's initializer-clauses give its first elements,
   the rest are value-initialized */
extern "C" int printf(const char *, ...);

struct S {
    int v;
    S() : v(7)
    {
    }
    S(int x) : v(x)
    {
    }
};

static int filled(int n)
{
    int *p = new int[n]{1, 2, 3};
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum = sum * 10 + p[i];
    delete[] p;
    return sum;
}

static int made(int n)
{
    S *p = new S[n]{4, 5};
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum = sum * 10 + p[i].v;
    delete[] p;
    return sum;
}

static constexpr int folded()
{
    int *p = new int[4]{1, 2};
    int sum = p[0] * 100 + p[1] * 10 + p[3];
    delete[] p;
    return sum;
}
static_assert(folded() == 120);

int main(int argc, char **)
{
    printf("%d %d %d %d\n", filled(argc + 2), filled(argc + 4), made(argc + 3),
           folded());
}
