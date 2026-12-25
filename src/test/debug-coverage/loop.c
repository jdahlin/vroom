// COVER x86_64: n=36 s=36 i=34
// COVER aarch64: n=40 s=40 i=40
/* A loop's counter and sum, in registers around a call.  (x86-64: the loop tests at its end, and
   behind it the counter, out of its scope there, is in no register.) */
int g(int);
int f(int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += g(i);
    return s;
}
