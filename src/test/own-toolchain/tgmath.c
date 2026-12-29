#include <tgmath.h>

int main(void)
{
    volatile float f = 4;
    volatile double d = 9;
    return sizeof(sqrt(f)) == sizeof(float) && sqrt(f) == 2 && sqrt(d) == 3 ? 0 : 1;
}
