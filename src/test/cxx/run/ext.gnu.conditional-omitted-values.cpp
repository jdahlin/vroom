/* [ext:gnu_conditional_omitted] the first operand once, as a value and as
   an object */
extern "C" int printf(const char *, ...);

static int calls;
static int next(int v)
{
    calls++;
    return v;
}

int main()
{
    int a = next(5) ?: 10, b = next(0) ?: 10;
    long l = next(0) ?: 7L;
    int values[3] = {0, 2, 0};
    int i = 0;
    int &chosen = values[i++] ?: values[i++];
    chosen += 30;
    int u = 3, v = 4;
    (u ?: v) = 9;
    printf("%d %d %ld %d %d %d %d %d\n", a, b, l, i, values[1], u, v, calls);
    return 0;
}
