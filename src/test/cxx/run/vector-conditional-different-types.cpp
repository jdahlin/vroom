/* cxx-run-flags: -flax-vector-conversions=all */
// [ext:gnu_vector_size] ?: with vector operands of different types: the
// ext vector of the same lanes, or the second operand's type with the
// third's bits reinterpreted.
#include <stdio.h>
typedef int int4 __attribute__((__vector_size__(16)));
typedef int int4e __attribute__((__ext_vector_type__(4)));
typedef short short8 __attribute__((__vector_size__(16)));
__attribute__((noinline)) int4e pick(bool c, int4 a, int4e b) { return c ? a : b; }
__attribute__((noinline)) int4 pick_bits(bool c, int4 a, short8 b) { return c ? a : b; }
int main() {
    int4 a = {1, 2, 3, 4};
    int4e b = {5, 6, 7, 8};
    short8 s = {1, 0, 2, 0, 3, 0, 4, 0};
    int4e x = pick(true, a, b), y = pick(false, a, b);
    int4 z = pick_bits(false, a, s);
    printf("%d %d %d %d\n", x[0], x[3], y[0], y[3]);
    printf("%d %d %d %d\n", z[0], z[1], z[2], z[3]);
    return 0;
}
