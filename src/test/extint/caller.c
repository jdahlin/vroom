#include "types.h"
int main(void)
{
    S x = (S)1 << (WIDTH - 2);
    if (add(x, -3) != x - 3 || add(-7, 2) != -5)
        return 1;
    if (flip(11) != (((U)1 << (WIDTH - 1)) | 11))
        return 2;
    return 0;
}
