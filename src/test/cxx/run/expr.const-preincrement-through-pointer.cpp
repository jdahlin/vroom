/* [expr.pre.incr]/1: in a constant evaluation, the lvalue of ++ of an
   object that is not named by a variable (++*p, ++a[i]): abseil's format
   parser */
extern "C" int printf(const char *, ...);

struct Out {
    int position = 0;
};

constexpr int next(int *counter, Out &out)
{
    out.position = ++*counter;
    int two[2] = {1, 2};
    int i = 0;
    const int &element = ++two[i];
    return out.position * 10 + element + --*counter;
}

constexpr int run()
{
    int counter = 4;
    Out out;
    return next(&counter, out) * 10 + counter;
}

static_assert(run() == 564);

int main()
{
    constexpr int value = run();
    printf("%d\n", value);
    return 0;
}
