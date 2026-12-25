/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.stc], [basic.link], [basic.start.main]: storage classes that are
   ill-formed */
static extern int a;
int f(static int x);
mutable int m;
int g();
static int g();
int c;
static int c;
extern int d;
static int d;
extern int e;
long e;
static int s;
int s;
struct S {
    extern int x;
    mutable int h();
};
void k()
{
    static int l();
}
void r()
{
    register int r;
}
static int main();
