// [expr.mptr.oper] (CWG1340): .* and ->* need no complete class when the
// object's class is the member pointer's own
#include <stdio.h>
struct B;
int get(B *a, int B::*p) { return a->*p + (*a).*p; }
struct B { int x, y; };
int main() {
    B b = {3, 4};
    int r = get(&b, &B::y);
    printf("%d\n", r);
    return r != 8;
}
