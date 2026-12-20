/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.lookup.argdep]/2: a function type's parameter of reference type
   associates the class it refers to; [over.ics.rank]/3.2.5: an int*
   prefers f(int*) to f(const int*), a const int* has only the second */
namespace N {
struct X {};
int pick(void (*p)(X &)) { return 6; }
}
int pick(bool) { return 1; }
int through(void (*p)(N::X &)) { return pick(p); }
void target(N::X &) {}

int f(int *) { return 10; }
int f(const int *) { return 20; }

int main()
{
    int i = 0;
    int *p = &i;
    const int *q = &i;
    return through(target) + f(p) + f(q) - 36;
}
