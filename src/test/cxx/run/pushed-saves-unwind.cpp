//% flags -fexceptions
// An exception passes frames whose callee-saved registers are pushed: the caller's values, which are in
// those registers, are back at the handler.  With one to six of them, a slot below them, and a call with
// arguments on the stack.
namespace
{

volatile int sink;

[[gnu::noinline]] void thrower(int a)
{
    if (a)
        throw a;
}

[[gnu::noinline]] int one(int a)
{
    thrower(a);
    return a + 1;
}

[[gnu::noinline]] int six(int a, int b, int c, int d, int e, int f)
{
    one(a);
    return a + b * c + d * e + f;
}

[[gnu::noinline]] int slot(int a, int b)
{
    volatile int values[9];
    values[b] = a;
    six(a, b, 1, 2, 3, 4);
    return values[b] + b;
}

[[gnu::noinline]] int stacked(int a, int b, int c, int d, int e, int f, int g, int h)
{
    sink = h + g;
    slot(a, b);
    return a - b + c - d + e - f;
}

[[gnu::noinline]] int through(int a, int b)
{
    return stacked(a, b, 1, 2, 3, 4, 5, 6) + b;
}

} // namespace

int main(int count, char **)
{
    int a = count * 3, b = count * 5, c = count * 7, d = count * 11, e = count * 13;
    try {
        sink = through(a, b);
        return 1;
    } catch (int value) {
        if (value != 3 || a != 3 || b != 5 || c != 7 || d != 11 || e != 13)
            return 2;
    }
    return through(0, b) == 5 + 0 - 5 + 1 - 2 + 3 - 4 ? 0 : 3;
}
