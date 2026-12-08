// COVER x86_64: x=5 a=33 b=7
// COVER aarch64: x=0 a=25 b=8
/* A parameter and locals across calls: what is live stays, to the end. */
int g(int);
int f(int x)
{
    int a = g(x);
    int b = g(a);
    return a + b;
}
