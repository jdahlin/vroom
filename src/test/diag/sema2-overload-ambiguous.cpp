/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.best]/3: two viable functions with the same conversion
   sequences, neither better: the call is ill-formed, in either order of
   declaration; by [over.ics.rank], each better for another argument or
   the same rank for one (q, g, r); [over.match.viable]/3: none viable
   once the implicit conversion sequences are formed (h) */
int f(int);
int f(int, ...);
int a()
{
    return f(1);
}
int g(int, ...);
int g(int);
int b()
{
    return g(1);
}
int q(bool);
int q(long);
int t1(char c)
{
    return q(c);
}
int g2(long);
int g2(float);
int t2()
{
    return g2(1);
}
int h(int *);
int h(double *);
int t3(float *pf)
{
    return h(pf);
}
int r(int, long);
int r(long, int);
int t4()
{
    return r(1, 1);
}
