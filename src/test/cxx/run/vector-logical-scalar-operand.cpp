// [ext:gnu_vector_size] && and || between a vector and a scalar: the
// scalar in every lane, each lane's truth combined into a mask.
#include <stdio.h>
typedef int vi4 __attribute__((__ext_vector_type__(4)));
typedef int gi4 __attribute__((vector_size(16)));
__attribute__((noinline)) vi4 and_(vi4 a, int b) { return a && b; }
__attribute__((noinline)) gi4 or_(int b, gi4 a) { return b || a; }
__attribute__((noinline)) vi4 and_bool(vi4 a, float x, float y) { return a && x > y; }
int main() {
    vi4 a = {0, 1, 2, 0};
    gi4 g = {0, 3, 0, 4};
    vi4 x = and_(a, 1), y = and_(a, 0);
    gi4 z = or_(0, g), w = or_(5, g);
    printf("%d %d %d %d | %d %d %d %d\n", x[0], x[1], x[2], x[3], y[0], y[1], y[2], y[3]);
    printf("%d %d %d %d | %d %d %d %d\n", z[0], z[1], z[2], z[3], w[0], w[1], w[2], w[3]);
    vi4 t = and_bool(a, 2.0f, 1.0f), f = and_bool(a, 1.0f, 2.0f);
    printf("%d %d %d %d | %d %d %d %d\n", t[0], t[1], t[2], t[3], f[0], f[1], f[2], f[3]);
    return 0;
}
