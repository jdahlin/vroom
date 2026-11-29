/* A complex product with an infinite operand is infinite (C Annex G), also
 * when the plain formula gives NaN + NaN*i: at run time and in constants. */
#include <stdio.h>

#define INF __builtin_inf()
#define QNAN __builtin_nan("")
#define SHOW(z)                                                                \
    printf("%g %g\n", (double)__real__(z), (double)__imag__(z))

static double _Complex stored =
    __builtin_complex(INF, QNAN) * __builtin_complex(1.0, 1.0);
static float _Complex stored_f =
    __builtin_complex(1e30f, 1e30f) * __builtin_complex(1e30f, -1e30f);

volatile double zero = 0, one = 1;

int main(void)
{
    double _Complex a = __builtin_complex(INF * one, QNAN);
    double _Complex b = __builtin_complex(one, one);
    float _Complex fa = a, fb = b;
    long double _Complex la = a, lb = b;

    SHOW(a * b);
    SHOW(b * a);
    SHOW(fa * fb);
    SHOW(la * lb);
    a *= b;
    SHOW(a);
    SHOW(b * b);
    SHOW(stored);
    SHOW(stored_f);
    SHOW(__builtin_complex(one / zero, one / zero) *
         __builtin_complex(one, zero));
    return 0;
}
