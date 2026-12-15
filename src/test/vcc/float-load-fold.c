/* A float or double read from memory by the arithmetic after it, in either operand's place, for
   the four operations: the results are those of values kept in registers. */
int printf(const char *, ...);

__attribute__((noinline)) static float f_add(float x, const float *p) { return x + *p; }
__attribute__((noinline)) static float f_add_rev(float x, const float *p) { return *p + x; }
__attribute__((noinline)) static float f_sub(float x, const float *p) { return x - *p; }
__attribute__((noinline)) static float f_sub_rev(float x, const float *p) { return *p - x; }
__attribute__((noinline)) static float f_mul(float x, const float *p) { return x * *p; }
__attribute__((noinline)) static float f_div(float x, const float *p) { return x / *p; }
__attribute__((noinline)) static float f_div_rev(float x, const float *p) { return *p / x; }
__attribute__((noinline)) static double d_sub(double x, const double *p) { return x - *p; }
__attribute__((noinline)) static double d_sub_rev(double x, const double *p) { return *p - x; }
__attribute__((noinline)) static double d_div_rev(double x, const double *p) { return *p / x; }
__attribute__((noinline)) static double d_mul(double x, const double *p) { return *p * x; }

int main(void)
{
    float fx = 12.0f, fy = 4.0f;
    double dx = 12.0, dy = 8.0;
    int bad = 0;

    bad += f_add(fx, &fy) != 16.0f;
    bad += f_add_rev(fx, &fy) != 16.0f;
    bad += f_sub(fx, &fy) != 8.0f;
    bad += f_sub_rev(fx, &fy) != -8.0f;
    bad += f_mul(fx, &fy) != 48.0f;
    bad += f_div(fx, &fy) != 3.0f;
    bad += f_div_rev(fx, &fy) != 1.0f / 3.0f;
    bad += d_sub(dx, &dy) != 4.0;
    bad += d_sub_rev(dx, &dy) != -4.0;
    bad += d_div_rev(dx, &dy) != 8.0 / 12.0;
    bad += d_mul(dx, &dy) != 96.0;
    printf("%d\n", bad);
    return bad != 0;
}
