// A condition decided by constants alone: the arm not taken is not built,
// so what it names needs no definition, at -O0 too.
extern unsigned never_defined;

static unsigned pick(unsigned cmd)
{
    if (cmd == (sizeof(int) < 16384 || never_defined))
        return 5;
    return (sizeof(int) == sizeof(int[1]) && sizeof(int) < 16384)
               ? 6
               : never_defined;
}

int main()
{
    volatile unsigned one = 1;
    if (pick(one) != 5 || pick(one + 1) != 6)
        return 1;
    if (!(sizeof(long) > 1) && never_defined)
        return 2;
    return 0;
}
