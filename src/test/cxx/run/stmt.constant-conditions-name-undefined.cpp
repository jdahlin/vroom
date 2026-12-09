// What a constant switch selector or an undecided __builtin_constant_p
// leaves unreachable is not built, at -O0 either: it names functions that
// nothing defines.
extern void bad();
extern int never(int);
int g;

void __attribute__((noinline)) select()
{
    int y = 0;
    switch (sizeof y) {
    case 4:
        g += 4;
        break;
    default:
        bad();
    }
    switch (3) {
    case 1 ... 5:
        g += 10;
    default:
        g += 100;
    }
    switch (-1) {
    case -2 ... 0:
        g += 1000;
        break;
    case 7:
        bad();
    }
}

int __attribute__((noinline)) hook(int v)
{
    if (__builtin_constant_p(v) && never(v))
        return -1;
    if (!__builtin_constant_p(v) || never(v + 1))
        return v + 1;
    return 0;
}

int main()
{
    volatile int v = 41;
    select();
    if (g != 1114)
        return 1;
    return hook(v) != 42;
}
