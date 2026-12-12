// [expr.unary.op]/3.1, [class.union.anon]/1: &C::m of a variant member of
// an anonymous union or struct in C has type T C::* and points at the
// unnamed object's offset plus the member's own ([abi:data-member-pointers]).
#include <stdio.h>
struct Z {
    int int_member;
    float float_member;
    union {
        int union_member;
        char bytes[4];
    };
    struct {
        short gap;
        long nested;
    };
};
template <int Z::*pm> int read(Z &z) { return z.*pm; }
int Z::*global = &Z::union_member;
int main() {
    Z z = {};
    z.int_member = 1;
    z.union_member = 77;
    z.nested = 5;
    int Z::*local = &Z::union_member;
    long Z::*n = &Z::nested;
    z.*n += 1;
    printf("%d %d %d %ld %d\n", z.*local, z.*global, read<&Z::union_member>(z),
           z.nested, local == global);
    return 0;
}
