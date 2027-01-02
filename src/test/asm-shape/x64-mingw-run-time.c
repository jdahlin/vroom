/* What MinGW's run-time library asks of a program: main calls __main first, which runs the constructors; a helper takes
 * an __int128 by its address, and long double comes back through a pointer.
 *
 * TARGET: x86_64-w64-mingw32
 * LEVEL: -O0 -O2
 * TEXT: main: callq.__main
 * NO-TEXT: other: __main
 * MATCH: quotient: leaq\t[^\n]*, %rcx\n(?:.*\n)*.*callq\t__divti3
 * MATCH: same: movups\t%xmm\d+, \(%r
 * NO-TEXT: same: fld
 */
int work(void);
int main(void)
{
    return work();
}
int other(void)
{
    return work() + 1;
}
__int128 quotient(long a, long b)
{
    return ((__int128)a << 64) / b;
}
long double same(long double a)
{
    return a;
}
