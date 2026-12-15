// [ext:gnu_zero_length_array] an anonymous union of only a flexible array
// member: size 0, placed at the next int boundary (clang's layout)

#include <stdlib.h>
struct faum { int l; union { int c1[]; }; };
static_assert(sizeof(faum) == 4, "");
int main()
{
    faum *p = (faum *)malloc(sizeof(faum) + 2 * sizeof(int));
    p->l = 2;
    p->c1[0] = 40;
    p->c1[1] = 2;
    int r = p->c1[0] + p->c1[1] - 42;
    free(p);
    return r;
}
