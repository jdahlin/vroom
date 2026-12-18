/* [expr.pre.incr]/1 (C++14; ill-formed from C++17): the increment of a bool
   sets it to true; the code generator refused "an increment of a bool". */
/* cxx-run-flags: -std=c++14 -w */
#include <stdio.h>

__attribute__((noinline)) int run(bool start, int which)
{
    bool b = start;
    if (which == 0) {
        int old = b++;
        return old * 10 + b;
    }
    int now = ++b;
    return now * 10 + b;
}

int main()
{
    printf("%d %d %d %d\n", run(false, 0), run(true, 0), run(false, 1),
           run(true, 1));
    return 0;
}
