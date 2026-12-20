/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [conv.prom] and [conv.integral] at run time and in constants.
   A static unsigned char initialized by 300 holds 44 ([conv.integral]/3:
   congruent modulo 2^8); its value goes through a local, an int
   parameter narrowed again, a promotion, a long long and back: the exit
   status is what arrives. */
unsigned char static_narrow = 300;
unsigned char narrow(int v)
{
    return v;
}
int promote(unsigned char c)
{
    return c;
}
long long widen(int v)
{
    return v;
}
int back(long long v)
{
    return v;
}
int main()
{
    unsigned char local = static_narrow;
    return back(widen(promote(narrow(local))));
}
