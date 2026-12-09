// [expr.cond], [class.temporary]: in a dynamic initializer, the temporary of
// the operand not taken is not destroyed
/* cxx-run-vflags: -fvir-cxx=only */
#include <stdio.h>
static int destroyed;
struct T {
    ~T() { destroyed++; }
};
static int use(const T &) { return 1; }
__attribute__((noinline)) static bool choose(bool b)
{
    volatile bool v = b;
    return v;
}
int skipped = choose(false) ? use(T{}) : 2;
int taken = choose(true) ? use(T{}) : 2;

int main()
{
    printf("%d %d %d\n", skipped, taken, destroyed);
}
