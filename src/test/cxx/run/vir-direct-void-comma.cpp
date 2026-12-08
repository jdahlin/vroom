/* cxx-run-vflags: -fvir-cxx=only */
/* [expr.comma]/1, [expr.type.conv]/2: a discarded comma of type void runs
   both operands in order; void() does nothing */
static int trace;
static void step(int d)
{
    trace = trace * 10 + d;
}
static void both()
{
    step(1), step(2);
    (void)0, step(3), void();
}
int main()
{
    both();
    return trace != 123;
}
