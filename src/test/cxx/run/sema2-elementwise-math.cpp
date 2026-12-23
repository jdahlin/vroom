/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [ext:clang_builtin_functions]: each __builtin_elementwise_ math builtin
   of a float vector and of a double is the library's function of each lane */
typedef float float4 __attribute__((vector_size(16)));

static float4 xs = {0.25f, 0.5f, 0.75f, 0.875f};
static float4 ys = {2.0f, -1.5f, 0.5f, 3.0f};
static double volatile one = 0.625, two = -2.5;

int main()
{
    float4 x = xs, y = ys;
    x[0] *= static_cast<float>(one * 1.6);
    y[0] *= static_cast<float>(one * 1.6);
    double a = one, b = two;
    int n = 0;
    float4 v1 = __builtin_elementwise_floor(x);
    for (int i = 0; i < 4; i++)
        n += v1[i] != __builtin_floorf(x[i]);
    n += __builtin_elementwise_floor(a) != __builtin_floor(a);
    float4 v2 = __builtin_elementwise_ceil(x);
    for (int i = 0; i < 4; i++)
        n += v2[i] != __builtin_ceilf(x[i]);
    n += __builtin_elementwise_ceil(a) != __builtin_ceil(a);
    float4 v3 = __builtin_elementwise_trunc(x);
    for (int i = 0; i < 4; i++)
        n += v3[i] != __builtin_truncf(x[i]);
    n += __builtin_elementwise_trunc(a) != __builtin_trunc(a);
    float4 v4 = __builtin_elementwise_rint(x);
    for (int i = 0; i < 4; i++)
        n += v4[i] != __builtin_rintf(x[i]);
    n += __builtin_elementwise_rint(a) != __builtin_rint(a);
    float4 v5 = __builtin_elementwise_nearbyint(x);
    for (int i = 0; i < 4; i++)
        n += v5[i] != __builtin_nearbyintf(x[i]);
    n += __builtin_elementwise_nearbyint(a) != __builtin_nearbyint(a);
    float4 v6 = __builtin_elementwise_round(x);
    for (int i = 0; i < 4; i++)
        n += v6[i] != __builtin_roundf(x[i]);
    n += __builtin_elementwise_round(a) != __builtin_round(a);
    float4 v7 = __builtin_elementwise_roundeven(x);
    for (int i = 0; i < 4; i++)
        n += v7[i] != __builtin_roundevenf(x[i]);
    n += __builtin_elementwise_roundeven(a) != __builtin_roundeven(a);
    float4 v8 = __builtin_elementwise_sin(x);
    for (int i = 0; i < 4; i++)
        n += v8[i] != __builtin_sinf(x[i]);
    n += __builtin_elementwise_sin(a) != __builtin_sin(a);
    float4 v9 = __builtin_elementwise_cos(x);
    for (int i = 0; i < 4; i++)
        n += v9[i] != __builtin_cosf(x[i]);
    n += __builtin_elementwise_cos(a) != __builtin_cos(a);
    float4 v10 = __builtin_elementwise_tan(x);
    for (int i = 0; i < 4; i++)
        n += v10[i] != __builtin_tanf(x[i]);
    n += __builtin_elementwise_tan(a) != __builtin_tan(a);
    float4 v11 = __builtin_elementwise_asin(x);
    for (int i = 0; i < 4; i++)
        n += v11[i] != __builtin_asinf(x[i]);
    n += __builtin_elementwise_asin(a) != __builtin_asin(a);
    float4 v12 = __builtin_elementwise_acos(x);
    for (int i = 0; i < 4; i++)
        n += v12[i] != __builtin_acosf(x[i]);
    n += __builtin_elementwise_acos(a) != __builtin_acos(a);
    float4 v13 = __builtin_elementwise_atan(x);
    for (int i = 0; i < 4; i++)
        n += v13[i] != __builtin_atanf(x[i]);
    n += __builtin_elementwise_atan(a) != __builtin_atan(a);
    float4 v14 = __builtin_elementwise_sinh(x);
    for (int i = 0; i < 4; i++)
        n += v14[i] != __builtin_sinhf(x[i]);
    n += __builtin_elementwise_sinh(a) != __builtin_sinh(a);
    float4 v15 = __builtin_elementwise_cosh(x);
    for (int i = 0; i < 4; i++)
        n += v15[i] != __builtin_coshf(x[i]);
    n += __builtin_elementwise_cosh(a) != __builtin_cosh(a);
    float4 v16 = __builtin_elementwise_tanh(x);
    for (int i = 0; i < 4; i++)
        n += v16[i] != __builtin_tanhf(x[i]);
    n += __builtin_elementwise_tanh(a) != __builtin_tanh(a);
    float4 v17 = __builtin_elementwise_exp(x);
    for (int i = 0; i < 4; i++)
        n += v17[i] != __builtin_expf(x[i]);
    n += __builtin_elementwise_exp(a) != __builtin_exp(a);
    float4 v18 = __builtin_elementwise_exp2(x);
    for (int i = 0; i < 4; i++)
        n += v18[i] != __builtin_exp2f(x[i]);
    n += __builtin_elementwise_exp2(a) != __builtin_exp2(a);
    float4 v19 = __builtin_elementwise_exp10(x);
    for (int i = 0; i < 4; i++)
        n += v19[i] != __builtin_exp10f(x[i]);
    n += __builtin_elementwise_exp10(a) != __builtin_exp10(a);
    float4 v20 = __builtin_elementwise_log(x);
    for (int i = 0; i < 4; i++)
        n += v20[i] != __builtin_logf(x[i]);
    n += __builtin_elementwise_log(a) != __builtin_log(a);
    float4 v21 = __builtin_elementwise_log2(x);
    for (int i = 0; i < 4; i++)
        n += v21[i] != __builtin_log2f(x[i]);
    n += __builtin_elementwise_log2(a) != __builtin_log2(a);
    float4 v22 = __builtin_elementwise_log10(x);
    for (int i = 0; i < 4; i++)
        n += v22[i] != __builtin_log10f(x[i]);
    n += __builtin_elementwise_log10(a) != __builtin_log10(a);
    float4 v23 = __builtin_elementwise_pow(x, y);
    for (int i = 0; i < 4; i++)
        n += v23[i] != __builtin_powf(x[i], y[i]);
    n += __builtin_elementwise_pow(a, b) != __builtin_pow(a, b);
    float4 v24 = __builtin_elementwise_atan2(x, y);
    for (int i = 0; i < 4; i++)
        n += v24[i] != __builtin_atan2f(x[i], y[i]);
    n += __builtin_elementwise_atan2(a, b) != __builtin_atan2(a, b);
    float4 v25 = __builtin_elementwise_fmod(x, y);
    for (int i = 0; i < 4; i++)
        n += v25[i] != __builtin_fmodf(x[i], y[i]);
    n += __builtin_elementwise_fmod(a, b) != __builtin_fmod(a, b);
    float4 v26 = __builtin_elementwise_copysign(x, y);
    for (int i = 0; i < 4; i++)
        n += v26[i] != __builtin_copysignf(x[i], y[i]);
    n += __builtin_elementwise_copysign(a, b) != __builtin_copysign(a, b);
    float4 v27 = __builtin_elementwise_maxnum(x, y);
    for (int i = 0; i < 4; i++)
        n += v27[i] != __builtin_fmaxf(x[i], y[i]);
    n += __builtin_elementwise_maxnum(a, b) != __builtin_fmax(a, b);
    float4 v28 = __builtin_elementwise_minnum(x, y);
    for (int i = 0; i < 4; i++)
        n += v28[i] != __builtin_fminf(x[i], y[i]);
    n += __builtin_elementwise_minnum(a, b) != __builtin_fmin(a, b);
    /* IEEE 754-2019's maximum and minimum: a NaN gives a NaN, and -0 is
       below +0 */
    static double volatile zero = 0.0;
    double positive = zero, negative = -positive;
    double nan = __builtin_nan("");
    n += __builtin_signbit(__builtin_elementwise_maximum(negative, positive));
    n += !__builtin_signbit(__builtin_elementwise_minimum(positive, negative));
    n += !__builtin_isnan(__builtin_elementwise_maximum(nan, a));
    n += !__builtin_isnan(__builtin_elementwise_minimum(a, nan));
    float4 v29 = __builtin_elementwise_maximum(x, y);
    float4 v30 = __builtin_elementwise_minimum(x, y);
    for (int i = 0; i < 4; i++) {
        n += v29[i] != __builtin_fmaxf(x[i], y[i]);
        n += v30[i] != __builtin_fminf(x[i], y[i]);
    }
    return n;
}
