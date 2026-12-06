/* [expr.rel]/4 in constant expressions: the addresses of designated
   subobjects of an object of static storage duration that is not usable in
   constant expressions compare by declaration order of the members and by
   subscript of the elements, without reading the object. */
#include <stdio.h>

struct C { int c[3]; };
struct D { int d; };
struct E : C, D {
    struct Inner { int f; } e;
    int g;
} e;
static_assert(&e.e.f < &e.g, "");
static_assert(&e.g > &e.e.f, "");
static_assert(&e.c[0] < &e.c[1], "");

struct Y { int i; int j; };
extern Y y[2];
static_assert(&y[0].i < &y[0].j, "");
static_assert(&y[0].j < &y[1].i, "");
static_assert(&y[0] != &y[1], "");
static_assert(&y[1].i >= &y[0].j, "");

Y y[2] = {{1, 2}, {3, 4}};

int main()
{
    printf("%d %d\n", y[0].j, y[1].i);
    return 0;
}
