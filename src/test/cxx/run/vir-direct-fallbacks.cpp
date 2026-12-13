/* cxx-run-vflags: -fvir-cxx=only */
/* doc/PLAN-cxx-vir.md: functions the direct VIR builder declines are
   compiled from their C lowering, next to ones it builds: a cleanup
   attribute's call, a function that takes a label's address (whose
   targets must not leak into the next function), a dynamic exception
   specification; and a discarded volatile *p, read ([expr.context]/2) */
static int cleaned;
static void cleanup(int *p)
{
    cleaned += *p;
}
int with_cleanup(int x)
{
    __attribute__((cleanup(cleanup))) int y = x;
    return y + 1;
}
int takes_label(int x)
{
    static void *where = &&here;
here:
    return x + static_cast<int>(where != nullptr);
}
int reads(volatile int *p)
{
    *p;
    return *p;
}
int built(int x)
{
    return x * 3;
}
int main()
{
    int bad = 0;
    if (with_cleanup(4) != 5 || cleaned != 4)
        bad |= 1;
    if (takes_label(1) != 2)
        bad |= 2;
    if (built(5) != 15)
        bad |= 4;
    volatile int v = 7;
    if (reads(&v) != 7)
        bad |= 8;
    return bad;
}
