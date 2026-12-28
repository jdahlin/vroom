/* vcc-requires: os=emscripten */
/* vcc-flags: -mno-nontrapping-fptoint */
/* Without the saturating conversions a float with no value in the integer type
 * must not trap, though its result is not defined (clang's: the least value,
 * or 0 for an unsigned type). */
#include <stdio.h>

volatile double nan_value, large = 1e30, small = -7.9;
volatile float large_float = -1e30f, edge = 4294967040.0f;

int main(void)
{
    nan_value = 0.0 / nan_value;
    printf("%d %d %d\n", (int)nan_value, (int)large, (int)small);
    printf("%lld %lld\n", (long long)nan_value, (long long)large_float);
    printf("%u %u %u\n", (unsigned)nan_value, (unsigned)large, (unsigned)edge);
    printf("%llu %llu\n", (unsigned long long)large,
           (unsigned long long)edge);
    printf("%d\n", (int)-2147483648.0 == (int)(volatile double){-2147483648.0});
    return 0;
}
