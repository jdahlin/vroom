/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.break], [stmt.cont], [stmt.label], [stmt.switch],
   [expr.pre.incr] misuses, on clang's lines and with its messages */
void outside()
{
    break;
}
void switch_only(int v)
{
    switch (v) {
    case 1:
        continue;
    }
}
void duplicates(int v)
{
    switch (v) {
    case 1:
    case 2:
    case 1:
        break;
    default:
    default:
        break;
    }
}
void negative(int v)
{
    switch (v) {
    case -1:
    case 3 - 4:
        break;
    }
}
void floating(double d)
{
    switch (d) {
    }
}
void constant()
{
    const int k = 0;
    k++;
}
void label(int v)
{
    case 3:
        v = 1;
}
