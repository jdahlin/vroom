/* References bound to variables of static storage duration in constant
   expressions ([expr.const]/3, /4: constant-initialized, potentially-constant,
   so usable): their address and the value they read when the referent is
   usable itself; the referent's value is not read when it is not. */
#include <stdio.h>

int x = 4;
int &rx = x;
static_assert(&rx == &x, "");
constexpr int *px = &rx;

const int c = 3;
const int &rc = c;
static_assert(rc == 3, "");

struct S { int a, b; };
S s = {1, 2};
S &rs = s;
static_assert(&rs.b == &s.b, "");

int main()
{
    int bad = 0;
    if (px != &x || *px != 4)
        bad |= 1;
    int a[rc] = {7, 8, 9};
    if (a[2] != 9 || rs.b != 2)
        bad |= 2;
    printf("%d\n", bad);
    return bad;
}
