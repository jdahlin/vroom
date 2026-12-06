// [cfenv.syn]: a pragma that changes the floating-point environment
// applies to the operations after it; those before it are folded
#include <stdio.h>

constexpr double third = 1.0 / 3.0;
constexpr int folded = int(3 * (1.0 / 3.0));
static_assert(folded == 1, "");
constexpr float sum = 1e38f + 1e38f;

#pragma float_control(precise, on, push)
double later(double x) { return x / 3.0; }
#pragma float_control(pop)

int main()
{
    printf("%.17g %d %g %.17g\n", third, folded, static_cast<double>(sum),
           later(1.0));
    return 0;
}
