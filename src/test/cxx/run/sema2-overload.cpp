/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [over.match.best] by [over.ics.rank]: exact match over
   promotion over conversion, qualification and reference binding
   tie-breakers, pointer to bool last, the ellipsis worst */
int f(int) { return 1; }
int f(double) { return 2; }
int g(long) { return 3; }
int g(float) { return 4; }
int k(int &) { return 5; }
int k(const int &) { return 6; }
int m(void *) { return 7; }
int m(const void *) { return 8; }
int p(int *) { return 9; }
int p(const int *) { return 10; }
int q(bool) { return 11; }
int q(long) { return 12; }
int r(int) { return 13; }
int r(...) { return 14; }
int s(int &&) { return 15; }
int s(const int &) { return 16; }
int t(const volatile int *) { return 17; }
int t(const int *) { return 18; }
int differs(int got, int want) { return got != want; }
int main()
{
    short sh = 1;
    float x = 1;
    char c = 'a';
    int i = 0;
    const int ci = 0;
    long l = 0;
    int *pi = &i;
    return differs(f(sh), 1) + differs(f(x), 2) + differs(f(c), 1) +
           differs(f(1.5), 2) + differs(g(l), 3) + differs(g(x), 4) +
           differs(k(i), 5) + differs(k(ci), 6) +
           differs(m(&i), 7) + differs(m(&ci), 8) + differs(p(pi), 9) +
           differs(p(&ci), 10) + differs(q(true), 11) + differs(q(pi), 11) +
           differs(r(1), 13) + differs(r(sh), 13) +
           differs(s(i), 16) +
           differs(t(&i), 18);
}
