/* a vector and a scalar: the scalar in every lane (whichever
   instructions are used), at each width and lane type */
int printf(const char *, ...);
static volatile int zero;
static int failed;
typedef float vf4 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vf4_0_vs(__typeof__((vf4){0} + (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a + s; }
static void t_vf4_0_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vf4_0_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(a[i] + s);
        if (r[i] != want) { printf("t_vf4_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_0_sv(__typeof__((float)1 + (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s + a; }
static void t_vf4_0_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vf4_0_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(s + a[i]);
        if (r[i] != want) { printf("t_vf4_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_1_vs(__typeof__((vf4){0} - (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a - s; }
static void t_vf4_1_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vf4_1_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(a[i] - s);
        if (r[i] != want) { printf("t_vf4_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_1_sv(__typeof__((float)1 - (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s - a; }
static void t_vf4_1_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vf4_1_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(s - a[i]);
        if (r[i] != want) { printf("t_vf4_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_2_vs(__typeof__((vf4){0} * (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a * s; }
static void t_vf4_2_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vf4_2_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(a[i] * s);
        if (r[i] != want) { printf("t_vf4_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_2_sv(__typeof__((float)1 * (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s * a; }
static void t_vf4_2_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vf4_2_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(s * a[i]);
        if (r[i] != want) { printf("t_vf4_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_3_vs(__typeof__((vf4){0} < (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a < s; }
static void t_vf4_3_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vf4_3_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vf4_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_3_sv(__typeof__((float)1 < (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s < a; }
static void t_vf4_3_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vf4_3_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vf4_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_4_vs(__typeof__((vf4){0} >= (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a >= s; }
static void t_vf4_4_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vf4_4_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vf4_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_4_sv(__typeof__((float)1 >= (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s >= a; }
static void t_vf4_4_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vf4_4_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vf4_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_5_vs(__typeof__((vf4){0} == (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a == s; }
static void t_vf4_5_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vf4_5_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vf4_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_5_sv(__typeof__((float)1 == (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s == a; }
static void t_vf4_5_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vf4_5_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vf4_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_6_vs(__typeof__((vf4){0} / (float)1) *r, vf4 *p, float s) { vf4 a = *p; *r = a / s; }
static void t_vf4_6_vs(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a / s) r; op_t_vf4_6_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(a[i] / s);
        if (r[i] != want) { printf("t_vf4_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf4_6_sv(__typeof__((float)1 / (vf4){0}) *r, vf4 *p, float s) { vf4 a = *p; *r = s / a; }
static void t_vf4_6_sv(void) {
    vf4 a; float s = (float)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s / a) r; op_t_vf4_6_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        float want = (float)(s / a[i]);
        if (r[i] != want) { printf("t_vf4_6_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef float vf8 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vf8_0_vs(__typeof__((vf8){0} + (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a + s; }
static void t_vf8_0_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vf8_0_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(a[i] + s);
        if (r[i] != want) { printf("t_vf8_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_0_sv(__typeof__((float)1 + (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s + a; }
static void t_vf8_0_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vf8_0_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(s + a[i]);
        if (r[i] != want) { printf("t_vf8_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_1_vs(__typeof__((vf8){0} - (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a - s; }
static void t_vf8_1_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vf8_1_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(a[i] - s);
        if (r[i] != want) { printf("t_vf8_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_1_sv(__typeof__((float)1 - (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s - a; }
static void t_vf8_1_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vf8_1_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(s - a[i]);
        if (r[i] != want) { printf("t_vf8_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_2_vs(__typeof__((vf8){0} * (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a * s; }
static void t_vf8_2_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vf8_2_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(a[i] * s);
        if (r[i] != want) { printf("t_vf8_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_2_sv(__typeof__((float)1 * (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s * a; }
static void t_vf8_2_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vf8_2_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(s * a[i]);
        if (r[i] != want) { printf("t_vf8_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_3_vs(__typeof__((vf8){0} < (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a < s; }
static void t_vf8_3_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vf8_3_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vf8_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_3_sv(__typeof__((float)1 < (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s < a; }
static void t_vf8_3_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vf8_3_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vf8_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_4_vs(__typeof__((vf8){0} >= (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a >= s; }
static void t_vf8_4_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vf8_4_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vf8_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_4_sv(__typeof__((float)1 >= (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s >= a; }
static void t_vf8_4_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vf8_4_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vf8_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_5_vs(__typeof__((vf8){0} == (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a == s; }
static void t_vf8_5_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vf8_5_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vf8_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_5_sv(__typeof__((float)1 == (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s == a; }
static void t_vf8_5_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vf8_5_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vf8_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_6_vs(__typeof__((vf8){0} / (float)1) *r, vf8 *p, float s) { vf8 a = *p; *r = a / s; }
static void t_vf8_6_vs(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a / s) r; op_t_vf8_6_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(a[i] / s);
        if (r[i] != want) { printf("t_vf8_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf8_6_sv(__typeof__((float)1 / (vf8){0}) *r, vf8 *p, float s) { vf8 a = *p; *r = s / a; }
static void t_vf8_6_sv(void) {
    vf8 a; float s = (float)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s / a) r; op_t_vf8_6_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        float want = (float)(s / a[i]);
        if (r[i] != want) { printf("t_vf8_6_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef float vf16 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vf16_0_vs(__typeof__((vf16){0} + (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a + s; }
static void t_vf16_0_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vf16_0_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(a[i] + s);
        if (r[i] != want) { printf("t_vf16_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_0_sv(__typeof__((float)1 + (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s + a; }
static void t_vf16_0_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vf16_0_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(s + a[i]);
        if (r[i] != want) { printf("t_vf16_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_1_vs(__typeof__((vf16){0} - (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a - s; }
static void t_vf16_1_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vf16_1_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(a[i] - s);
        if (r[i] != want) { printf("t_vf16_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_1_sv(__typeof__((float)1 - (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s - a; }
static void t_vf16_1_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vf16_1_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(s - a[i]);
        if (r[i] != want) { printf("t_vf16_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_2_vs(__typeof__((vf16){0} * (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a * s; }
static void t_vf16_2_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vf16_2_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(a[i] * s);
        if (r[i] != want) { printf("t_vf16_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_2_sv(__typeof__((float)1 * (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s * a; }
static void t_vf16_2_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vf16_2_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(s * a[i]);
        if (r[i] != want) { printf("t_vf16_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_3_vs(__typeof__((vf16){0} < (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a < s; }
static void t_vf16_3_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vf16_3_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vf16_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_3_sv(__typeof__((float)1 < (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s < a; }
static void t_vf16_3_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vf16_3_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vf16_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_4_vs(__typeof__((vf16){0} >= (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a >= s; }
static void t_vf16_4_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vf16_4_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vf16_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_4_sv(__typeof__((float)1 >= (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s >= a; }
static void t_vf16_4_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vf16_4_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vf16_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_5_vs(__typeof__((vf16){0} == (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a == s; }
static void t_vf16_5_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vf16_5_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vf16_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_5_sv(__typeof__((float)1 == (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s == a; }
static void t_vf16_5_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vf16_5_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vf16_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_6_vs(__typeof__((vf16){0} / (float)1) *r, vf16 *p, float s) { vf16 a = *p; *r = a / s; }
static void t_vf16_6_vs(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(a / s) r; op_t_vf16_6_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(a[i] / s);
        if (r[i] != want) { printf("t_vf16_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vf16_6_sv(__typeof__((float)1 / (vf16){0}) *r, vf16 *p, float s) { vf16 a = *p; *r = s / a; }
static void t_vf16_6_sv(void) {
    vf16 a; float s = (float)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (float)(i + 1 + zero);
    __typeof__(s / a) r; op_t_vf16_6_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        float want = (float)(s / a[i]);
        if (r[i] != want) { printf("t_vf16_6_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef double vd2 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vd2_0_vs(__typeof__((vd2){0} + (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a + s; }
static void t_vd2_0_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vd2_0_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(a[i] + s);
        if (r[i] != want) { printf("t_vd2_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_0_sv(__typeof__((double)1 + (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s + a; }
static void t_vd2_0_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vd2_0_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(s + a[i]);
        if (r[i] != want) { printf("t_vd2_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_1_vs(__typeof__((vd2){0} - (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a - s; }
static void t_vd2_1_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vd2_1_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(a[i] - s);
        if (r[i] != want) { printf("t_vd2_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_1_sv(__typeof__((double)1 - (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s - a; }
static void t_vd2_1_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vd2_1_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(s - a[i]);
        if (r[i] != want) { printf("t_vd2_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_2_vs(__typeof__((vd2){0} * (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a * s; }
static void t_vd2_2_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vd2_2_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(a[i] * s);
        if (r[i] != want) { printf("t_vd2_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_2_sv(__typeof__((double)1 * (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s * a; }
static void t_vd2_2_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vd2_2_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(s * a[i]);
        if (r[i] != want) { printf("t_vd2_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_3_vs(__typeof__((vd2){0} < (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a < s; }
static void t_vd2_3_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vd2_3_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vd2_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_3_sv(__typeof__((double)1 < (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s < a; }
static void t_vd2_3_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vd2_3_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vd2_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_4_vs(__typeof__((vd2){0} >= (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a >= s; }
static void t_vd2_4_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vd2_4_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vd2_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_4_sv(__typeof__((double)1 >= (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s >= a; }
static void t_vd2_4_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vd2_4_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vd2_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_5_vs(__typeof__((vd2){0} == (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a == s; }
static void t_vd2_5_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vd2_5_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vd2_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_5_sv(__typeof__((double)1 == (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s == a; }
static void t_vd2_5_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vd2_5_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vd2_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_6_vs(__typeof__((vd2){0} / (double)1) *r, vd2 *p, double s) { vd2 a = *p; *r = a / s; }
static void t_vd2_6_vs(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a / s) r; op_t_vd2_6_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(a[i] / s);
        if (r[i] != want) { printf("t_vd2_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd2_6_sv(__typeof__((double)1 / (vd2){0}) *r, vd2 *p, double s) { vd2 a = *p; *r = s / a; }
static void t_vd2_6_sv(void) {
    vd2 a; double s = (double)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s / a) r; op_t_vd2_6_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        double want = (double)(s / a[i]);
        if (r[i] != want) { printf("t_vd2_6_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef double vd4 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vd4_0_vs(__typeof__((vd4){0} + (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a + s; }
static void t_vd4_0_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vd4_0_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(a[i] + s);
        if (r[i] != want) { printf("t_vd4_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_0_sv(__typeof__((double)1 + (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s + a; }
static void t_vd4_0_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vd4_0_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(s + a[i]);
        if (r[i] != want) { printf("t_vd4_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_1_vs(__typeof__((vd4){0} - (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a - s; }
static void t_vd4_1_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vd4_1_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(a[i] - s);
        if (r[i] != want) { printf("t_vd4_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_1_sv(__typeof__((double)1 - (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s - a; }
static void t_vd4_1_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vd4_1_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(s - a[i]);
        if (r[i] != want) { printf("t_vd4_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_2_vs(__typeof__((vd4){0} * (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a * s; }
static void t_vd4_2_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vd4_2_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(a[i] * s);
        if (r[i] != want) { printf("t_vd4_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_2_sv(__typeof__((double)1 * (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s * a; }
static void t_vd4_2_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vd4_2_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(s * a[i]);
        if (r[i] != want) { printf("t_vd4_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_3_vs(__typeof__((vd4){0} < (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a < s; }
static void t_vd4_3_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vd4_3_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vd4_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_3_sv(__typeof__((double)1 < (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s < a; }
static void t_vd4_3_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vd4_3_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vd4_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_4_vs(__typeof__((vd4){0} >= (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a >= s; }
static void t_vd4_4_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vd4_4_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vd4_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_4_sv(__typeof__((double)1 >= (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s >= a; }
static void t_vd4_4_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vd4_4_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vd4_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_5_vs(__typeof__((vd4){0} == (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a == s; }
static void t_vd4_5_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vd4_5_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vd4_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_5_sv(__typeof__((double)1 == (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s == a; }
static void t_vd4_5_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vd4_5_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vd4_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_6_vs(__typeof__((vd4){0} / (double)1) *r, vd4 *p, double s) { vd4 a = *p; *r = a / s; }
static void t_vd4_6_vs(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a / s) r; op_t_vd4_6_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(a[i] / s);
        if (r[i] != want) { printf("t_vd4_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd4_6_sv(__typeof__((double)1 / (vd4){0}) *r, vd4 *p, double s) { vd4 a = *p; *r = s / a; }
static void t_vd4_6_sv(void) {
    vd4 a; double s = (double)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s / a) r; op_t_vd4_6_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        double want = (double)(s / a[i]);
        if (r[i] != want) { printf("t_vd4_6_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef double vd8 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vd8_0_vs(__typeof__((vd8){0} + (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a + s; }
static void t_vd8_0_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vd8_0_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(a[i] + s);
        if (r[i] != want) { printf("t_vd8_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_0_sv(__typeof__((double)1 + (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s + a; }
static void t_vd8_0_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vd8_0_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(s + a[i]);
        if (r[i] != want) { printf("t_vd8_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_1_vs(__typeof__((vd8){0} - (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a - s; }
static void t_vd8_1_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vd8_1_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(a[i] - s);
        if (r[i] != want) { printf("t_vd8_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_1_sv(__typeof__((double)1 - (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s - a; }
static void t_vd8_1_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vd8_1_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(s - a[i]);
        if (r[i] != want) { printf("t_vd8_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_2_vs(__typeof__((vd8){0} * (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a * s; }
static void t_vd8_2_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vd8_2_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(a[i] * s);
        if (r[i] != want) { printf("t_vd8_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_2_sv(__typeof__((double)1 * (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s * a; }
static void t_vd8_2_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vd8_2_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(s * a[i]);
        if (r[i] != want) { printf("t_vd8_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_3_vs(__typeof__((vd8){0} < (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a < s; }
static void t_vd8_3_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vd8_3_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vd8_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_3_sv(__typeof__((double)1 < (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s < a; }
static void t_vd8_3_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vd8_3_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vd8_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_4_vs(__typeof__((vd8){0} >= (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a >= s; }
static void t_vd8_4_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vd8_4_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vd8_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_4_sv(__typeof__((double)1 >= (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s >= a; }
static void t_vd8_4_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vd8_4_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vd8_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_5_vs(__typeof__((vd8){0} == (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a == s; }
static void t_vd8_5_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vd8_5_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vd8_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_5_sv(__typeof__((double)1 == (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s == a; }
static void t_vd8_5_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vd8_5_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vd8_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_6_vs(__typeof__((vd8){0} / (double)1) *r, vd8 *p, double s) { vd8 a = *p; *r = a / s; }
static void t_vd8_6_vs(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(a / s) r; op_t_vd8_6_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(a[i] / s);
        if (r[i] != want) { printf("t_vd8_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vd8_6_sv(__typeof__((double)1 / (vd8){0}) *r, vd8 *p, double s) { vd8 a = *p; *r = s / a; }
static void t_vd8_6_sv(void) {
    vd8 a; double s = (double)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (double)(i + 1 + zero);
    __typeof__(s / a) r; op_t_vd8_6_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        double want = (double)(s / a[i]);
        if (r[i] != want) { printf("t_vd8_6_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef int vi4 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vi4_0_vs(__typeof__((vi4){0} + (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a + s; }
static void t_vi4_0_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vi4_0_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(a[i] + s);
        if (r[i] != want) { printf("t_vi4_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_0_sv(__typeof__((int)1 + (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s + a; }
static void t_vi4_0_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vi4_0_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(s + a[i]);
        if (r[i] != want) { printf("t_vi4_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_1_vs(__typeof__((vi4){0} - (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a - s; }
static void t_vi4_1_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vi4_1_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(a[i] - s);
        if (r[i] != want) { printf("t_vi4_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_1_sv(__typeof__((int)1 - (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s - a; }
static void t_vi4_1_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vi4_1_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(s - a[i]);
        if (r[i] != want) { printf("t_vi4_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_2_vs(__typeof__((vi4){0} * (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a * s; }
static void t_vi4_2_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vi4_2_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(a[i] * s);
        if (r[i] != want) { printf("t_vi4_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_2_sv(__typeof__((int)1 * (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s * a; }
static void t_vi4_2_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vi4_2_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(s * a[i]);
        if (r[i] != want) { printf("t_vi4_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_3_vs(__typeof__((vi4){0} < (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a < s; }
static void t_vi4_3_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vi4_3_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vi4_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_3_sv(__typeof__((int)1 < (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s < a; }
static void t_vi4_3_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vi4_3_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vi4_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_4_vs(__typeof__((vi4){0} >= (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a >= s; }
static void t_vi4_4_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vi4_4_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vi4_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_4_sv(__typeof__((int)1 >= (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s >= a; }
static void t_vi4_4_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vi4_4_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vi4_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_5_vs(__typeof__((vi4){0} == (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a == s; }
static void t_vi4_5_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vi4_5_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vi4_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_5_sv(__typeof__((int)1 == (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s == a; }
static void t_vi4_5_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vi4_5_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vi4_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_6_vs(__typeof__((vi4){0} & (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a & s; }
static void t_vi4_6_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vi4_6_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(a[i] & s);
        if (r[i] != want) { printf("t_vi4_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_6_sv(__typeof__((int)1 & (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s & a; }
static void t_vi4_6_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vi4_6_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(s & a[i]);
        if (r[i] != want) { printf("t_vi4_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_7_vs(__typeof__((vi4){0} | (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a | s; }
static void t_vi4_7_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vi4_7_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(a[i] | s);
        if (r[i] != want) { printf("t_vi4_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_7_sv(__typeof__((int)1 | (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s | a; }
static void t_vi4_7_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vi4_7_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(s | a[i]);
        if (r[i] != want) { printf("t_vi4_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_8_vs(__typeof__((vi4){0} ^ (int)1) *r, vi4 *p, int s) { vi4 a = *p; *r = a ^ s; }
static void t_vi4_8_vs(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vi4_8_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(a[i] ^ s);
        if (r[i] != want) { printf("t_vi4_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi4_8_sv(__typeof__((int)1 ^ (vi4){0}) *r, vi4 *p, int s) { vi4 a = *p; *r = s ^ a; }
static void t_vi4_8_sv(void) {
    vi4 a; int s = (int)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vi4_8_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (int)(s ^ a[i]);
        if (r[i] != want) { printf("t_vi4_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef int vi8 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vi8_0_vs(__typeof__((vi8){0} + (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a + s; }
static void t_vi8_0_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vi8_0_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(a[i] + s);
        if (r[i] != want) { printf("t_vi8_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_0_sv(__typeof__((int)1 + (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s + a; }
static void t_vi8_0_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vi8_0_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(s + a[i]);
        if (r[i] != want) { printf("t_vi8_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_1_vs(__typeof__((vi8){0} - (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a - s; }
static void t_vi8_1_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vi8_1_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(a[i] - s);
        if (r[i] != want) { printf("t_vi8_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_1_sv(__typeof__((int)1 - (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s - a; }
static void t_vi8_1_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vi8_1_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(s - a[i]);
        if (r[i] != want) { printf("t_vi8_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_2_vs(__typeof__((vi8){0} * (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a * s; }
static void t_vi8_2_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vi8_2_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(a[i] * s);
        if (r[i] != want) { printf("t_vi8_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_2_sv(__typeof__((int)1 * (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s * a; }
static void t_vi8_2_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vi8_2_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(s * a[i]);
        if (r[i] != want) { printf("t_vi8_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_3_vs(__typeof__((vi8){0} < (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a < s; }
static void t_vi8_3_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vi8_3_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vi8_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_3_sv(__typeof__((int)1 < (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s < a; }
static void t_vi8_3_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vi8_3_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vi8_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_4_vs(__typeof__((vi8){0} >= (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a >= s; }
static void t_vi8_4_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vi8_4_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vi8_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_4_sv(__typeof__((int)1 >= (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s >= a; }
static void t_vi8_4_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vi8_4_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vi8_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_5_vs(__typeof__((vi8){0} == (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a == s; }
static void t_vi8_5_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vi8_5_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vi8_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_5_sv(__typeof__((int)1 == (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s == a; }
static void t_vi8_5_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vi8_5_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vi8_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_6_vs(__typeof__((vi8){0} & (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a & s; }
static void t_vi8_6_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vi8_6_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(a[i] & s);
        if (r[i] != want) { printf("t_vi8_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_6_sv(__typeof__((int)1 & (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s & a; }
static void t_vi8_6_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vi8_6_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(s & a[i]);
        if (r[i] != want) { printf("t_vi8_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_7_vs(__typeof__((vi8){0} | (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a | s; }
static void t_vi8_7_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vi8_7_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(a[i] | s);
        if (r[i] != want) { printf("t_vi8_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_7_sv(__typeof__((int)1 | (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s | a; }
static void t_vi8_7_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vi8_7_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(s | a[i]);
        if (r[i] != want) { printf("t_vi8_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_8_vs(__typeof__((vi8){0} ^ (int)1) *r, vi8 *p, int s) { vi8 a = *p; *r = a ^ s; }
static void t_vi8_8_vs(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vi8_8_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(a[i] ^ s);
        if (r[i] != want) { printf("t_vi8_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi8_8_sv(__typeof__((int)1 ^ (vi8){0}) *r, vi8 *p, int s) { vi8 a = *p; *r = s ^ a; }
static void t_vi8_8_sv(void) {
    vi8 a; int s = (int)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vi8_8_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (int)(s ^ a[i]);
        if (r[i] != want) { printf("t_vi8_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef int vi16 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vi16_0_vs(__typeof__((vi16){0} + (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a + s; }
static void t_vi16_0_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vi16_0_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(a[i] + s);
        if (r[i] != want) { printf("t_vi16_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_0_sv(__typeof__((int)1 + (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s + a; }
static void t_vi16_0_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vi16_0_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(s + a[i]);
        if (r[i] != want) { printf("t_vi16_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_1_vs(__typeof__((vi16){0} - (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a - s; }
static void t_vi16_1_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vi16_1_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(a[i] - s);
        if (r[i] != want) { printf("t_vi16_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_1_sv(__typeof__((int)1 - (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s - a; }
static void t_vi16_1_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vi16_1_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(s - a[i]);
        if (r[i] != want) { printf("t_vi16_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_2_vs(__typeof__((vi16){0} * (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a * s; }
static void t_vi16_2_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vi16_2_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(a[i] * s);
        if (r[i] != want) { printf("t_vi16_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_2_sv(__typeof__((int)1 * (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s * a; }
static void t_vi16_2_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vi16_2_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(s * a[i]);
        if (r[i] != want) { printf("t_vi16_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_3_vs(__typeof__((vi16){0} < (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a < s; }
static void t_vi16_3_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vi16_3_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vi16_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_3_sv(__typeof__((int)1 < (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s < a; }
static void t_vi16_3_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vi16_3_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vi16_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_4_vs(__typeof__((vi16){0} >= (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a >= s; }
static void t_vi16_4_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vi16_4_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vi16_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_4_sv(__typeof__((int)1 >= (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s >= a; }
static void t_vi16_4_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vi16_4_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vi16_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_5_vs(__typeof__((vi16){0} == (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a == s; }
static void t_vi16_5_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vi16_5_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vi16_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_5_sv(__typeof__((int)1 == (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s == a; }
static void t_vi16_5_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vi16_5_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vi16_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_6_vs(__typeof__((vi16){0} & (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a & s; }
static void t_vi16_6_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vi16_6_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(a[i] & s);
        if (r[i] != want) { printf("t_vi16_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_6_sv(__typeof__((int)1 & (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s & a; }
static void t_vi16_6_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vi16_6_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(s & a[i]);
        if (r[i] != want) { printf("t_vi16_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_7_vs(__typeof__((vi16){0} | (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a | s; }
static void t_vi16_7_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vi16_7_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(a[i] | s);
        if (r[i] != want) { printf("t_vi16_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_7_sv(__typeof__((int)1 | (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s | a; }
static void t_vi16_7_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vi16_7_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(s | a[i]);
        if (r[i] != want) { printf("t_vi16_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_8_vs(__typeof__((vi16){0} ^ (int)1) *r, vi16 *p, int s) { vi16 a = *p; *r = a ^ s; }
static void t_vi16_8_vs(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vi16_8_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(a[i] ^ s);
        if (r[i] != want) { printf("t_vi16_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vi16_8_sv(__typeof__((int)1 ^ (vi16){0}) *r, vi16 *p, int s) { vi16 a = *p; *r = s ^ a; }
static void t_vi16_8_sv(void) {
    vi16 a; int s = (int)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (int)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vi16_8_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (int)(s ^ a[i]);
        if (r[i] != want) { printf("t_vi16_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef unsigned vu4 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vu4_0_vs(__typeof__((vu4){0} + (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a + s; }
static void t_vu4_0_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vu4_0_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(a[i] + s);
        if (r[i] != want) { printf("t_vu4_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_0_sv(__typeof__((unsigned)1 + (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s + a; }
static void t_vu4_0_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vu4_0_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(s + a[i]);
        if (r[i] != want) { printf("t_vu4_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_1_vs(__typeof__((vu4){0} - (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a - s; }
static void t_vu4_1_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vu4_1_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(a[i] - s);
        if (r[i] != want) { printf("t_vu4_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_1_sv(__typeof__((unsigned)1 - (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s - a; }
static void t_vu4_1_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vu4_1_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(s - a[i]);
        if (r[i] != want) { printf("t_vu4_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_2_vs(__typeof__((vu4){0} * (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a * s; }
static void t_vu4_2_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vu4_2_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(a[i] * s);
        if (r[i] != want) { printf("t_vu4_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_2_sv(__typeof__((unsigned)1 * (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s * a; }
static void t_vu4_2_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vu4_2_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(s * a[i]);
        if (r[i] != want) { printf("t_vu4_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_3_vs(__typeof__((vu4){0} < (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a < s; }
static void t_vu4_3_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vu4_3_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vu4_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_3_sv(__typeof__((unsigned)1 < (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s < a; }
static void t_vu4_3_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vu4_3_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vu4_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_4_vs(__typeof__((vu4){0} >= (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a >= s; }
static void t_vu4_4_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vu4_4_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vu4_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_4_sv(__typeof__((unsigned)1 >= (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s >= a; }
static void t_vu4_4_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vu4_4_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vu4_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_5_vs(__typeof__((vu4){0} == (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a == s; }
static void t_vu4_5_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vu4_5_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vu4_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_5_sv(__typeof__((unsigned)1 == (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s == a; }
static void t_vu4_5_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vu4_5_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vu4_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_6_vs(__typeof__((vu4){0} & (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a & s; }
static void t_vu4_6_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vu4_6_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(a[i] & s);
        if (r[i] != want) { printf("t_vu4_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_6_sv(__typeof__((unsigned)1 & (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s & a; }
static void t_vu4_6_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vu4_6_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(s & a[i]);
        if (r[i] != want) { printf("t_vu4_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_7_vs(__typeof__((vu4){0} | (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a | s; }
static void t_vu4_7_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vu4_7_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(a[i] | s);
        if (r[i] != want) { printf("t_vu4_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_7_sv(__typeof__((unsigned)1 | (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s | a; }
static void t_vu4_7_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vu4_7_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(s | a[i]);
        if (r[i] != want) { printf("t_vu4_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_8_vs(__typeof__((vu4){0} ^ (unsigned)1) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = a ^ s; }
static void t_vu4_8_vs(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vu4_8_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(a[i] ^ s);
        if (r[i] != want) { printf("t_vu4_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu4_8_sv(__typeof__((unsigned)1 ^ (vu4){0}) *r, vu4 *p, unsigned s) { vu4 a = *p; *r = s ^ a; }
static void t_vu4_8_sv(void) {
    vu4 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vu4_8_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        unsigned want = (unsigned)(s ^ a[i]);
        if (r[i] != want) { printf("t_vu4_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef unsigned vu8 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vu8_0_vs(__typeof__((vu8){0} + (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a + s; }
static void t_vu8_0_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vu8_0_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(a[i] + s);
        if (r[i] != want) { printf("t_vu8_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_0_sv(__typeof__((unsigned)1 + (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s + a; }
static void t_vu8_0_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vu8_0_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(s + a[i]);
        if (r[i] != want) { printf("t_vu8_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_1_vs(__typeof__((vu8){0} - (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a - s; }
static void t_vu8_1_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vu8_1_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(a[i] - s);
        if (r[i] != want) { printf("t_vu8_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_1_sv(__typeof__((unsigned)1 - (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s - a; }
static void t_vu8_1_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vu8_1_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(s - a[i]);
        if (r[i] != want) { printf("t_vu8_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_2_vs(__typeof__((vu8){0} * (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a * s; }
static void t_vu8_2_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vu8_2_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(a[i] * s);
        if (r[i] != want) { printf("t_vu8_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_2_sv(__typeof__((unsigned)1 * (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s * a; }
static void t_vu8_2_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vu8_2_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(s * a[i]);
        if (r[i] != want) { printf("t_vu8_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_3_vs(__typeof__((vu8){0} < (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a < s; }
static void t_vu8_3_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vu8_3_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vu8_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_3_sv(__typeof__((unsigned)1 < (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s < a; }
static void t_vu8_3_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vu8_3_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vu8_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_4_vs(__typeof__((vu8){0} >= (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a >= s; }
static void t_vu8_4_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vu8_4_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vu8_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_4_sv(__typeof__((unsigned)1 >= (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s >= a; }
static void t_vu8_4_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vu8_4_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vu8_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_5_vs(__typeof__((vu8){0} == (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a == s; }
static void t_vu8_5_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vu8_5_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vu8_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_5_sv(__typeof__((unsigned)1 == (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s == a; }
static void t_vu8_5_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vu8_5_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vu8_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_6_vs(__typeof__((vu8){0} & (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a & s; }
static void t_vu8_6_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vu8_6_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(a[i] & s);
        if (r[i] != want) { printf("t_vu8_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_6_sv(__typeof__((unsigned)1 & (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s & a; }
static void t_vu8_6_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vu8_6_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(s & a[i]);
        if (r[i] != want) { printf("t_vu8_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_7_vs(__typeof__((vu8){0} | (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a | s; }
static void t_vu8_7_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vu8_7_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(a[i] | s);
        if (r[i] != want) { printf("t_vu8_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_7_sv(__typeof__((unsigned)1 | (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s | a; }
static void t_vu8_7_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vu8_7_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(s | a[i]);
        if (r[i] != want) { printf("t_vu8_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_8_vs(__typeof__((vu8){0} ^ (unsigned)1) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = a ^ s; }
static void t_vu8_8_vs(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vu8_8_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(a[i] ^ s);
        if (r[i] != want) { printf("t_vu8_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu8_8_sv(__typeof__((unsigned)1 ^ (vu8){0}) *r, vu8 *p, unsigned s) { vu8 a = *p; *r = s ^ a; }
static void t_vu8_8_sv(void) {
    vu8 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vu8_8_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        unsigned want = (unsigned)(s ^ a[i]);
        if (r[i] != want) { printf("t_vu8_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef unsigned vu16 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vu16_0_vs(__typeof__((vu16){0} + (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a + s; }
static void t_vu16_0_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vu16_0_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(a[i] + s);
        if (r[i] != want) { printf("t_vu16_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_0_sv(__typeof__((unsigned)1 + (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s + a; }
static void t_vu16_0_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vu16_0_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(s + a[i]);
        if (r[i] != want) { printf("t_vu16_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_1_vs(__typeof__((vu16){0} - (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a - s; }
static void t_vu16_1_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vu16_1_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(a[i] - s);
        if (r[i] != want) { printf("t_vu16_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_1_sv(__typeof__((unsigned)1 - (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s - a; }
static void t_vu16_1_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vu16_1_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(s - a[i]);
        if (r[i] != want) { printf("t_vu16_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_2_vs(__typeof__((vu16){0} * (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a * s; }
static void t_vu16_2_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vu16_2_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(a[i] * s);
        if (r[i] != want) { printf("t_vu16_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_2_sv(__typeof__((unsigned)1 * (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s * a; }
static void t_vu16_2_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vu16_2_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(s * a[i]);
        if (r[i] != want) { printf("t_vu16_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_3_vs(__typeof__((vu16){0} < (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a < s; }
static void t_vu16_3_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vu16_3_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vu16_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_3_sv(__typeof__((unsigned)1 < (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s < a; }
static void t_vu16_3_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vu16_3_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vu16_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_4_vs(__typeof__((vu16){0} >= (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a >= s; }
static void t_vu16_4_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vu16_4_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vu16_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_4_sv(__typeof__((unsigned)1 >= (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s >= a; }
static void t_vu16_4_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vu16_4_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vu16_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_5_vs(__typeof__((vu16){0} == (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a == s; }
static void t_vu16_5_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vu16_5_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vu16_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_5_sv(__typeof__((unsigned)1 == (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s == a; }
static void t_vu16_5_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vu16_5_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vu16_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_6_vs(__typeof__((vu16){0} & (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a & s; }
static void t_vu16_6_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vu16_6_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(a[i] & s);
        if (r[i] != want) { printf("t_vu16_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_6_sv(__typeof__((unsigned)1 & (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s & a; }
static void t_vu16_6_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vu16_6_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(s & a[i]);
        if (r[i] != want) { printf("t_vu16_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_7_vs(__typeof__((vu16){0} | (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a | s; }
static void t_vu16_7_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vu16_7_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(a[i] | s);
        if (r[i] != want) { printf("t_vu16_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_7_sv(__typeof__((unsigned)1 | (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s | a; }
static void t_vu16_7_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vu16_7_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(s | a[i]);
        if (r[i] != want) { printf("t_vu16_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_8_vs(__typeof__((vu16){0} ^ (unsigned)1) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = a ^ s; }
static void t_vu16_8_vs(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vu16_8_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(a[i] ^ s);
        if (r[i] != want) { printf("t_vu16_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vu16_8_sv(__typeof__((unsigned)1 ^ (vu16){0}) *r, vu16 *p, unsigned s) { vu16 a = *p; *r = s ^ a; }
static void t_vu16_8_sv(void) {
    vu16 a; unsigned s = (unsigned)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vu16_8_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned want = (unsigned)(s ^ a[i]);
        if (r[i] != want) { printf("t_vu16_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef short vs8 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vs8_0_vs(__typeof__((vs8){0} + (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a + s; }
static void t_vs8_0_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vs8_0_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(a[i] + s);
        if (r[i] != want) { printf("t_vs8_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_0_sv(__typeof__((short)1 + (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s + a; }
static void t_vs8_0_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vs8_0_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(s + a[i]);
        if (r[i] != want) { printf("t_vs8_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_1_vs(__typeof__((vs8){0} - (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a - s; }
static void t_vs8_1_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vs8_1_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(a[i] - s);
        if (r[i] != want) { printf("t_vs8_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_1_sv(__typeof__((short)1 - (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s - a; }
static void t_vs8_1_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vs8_1_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(s - a[i]);
        if (r[i] != want) { printf("t_vs8_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_2_vs(__typeof__((vs8){0} * (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a * s; }
static void t_vs8_2_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vs8_2_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(a[i] * s);
        if (r[i] != want) { printf("t_vs8_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_2_sv(__typeof__((short)1 * (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s * a; }
static void t_vs8_2_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vs8_2_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(s * a[i]);
        if (r[i] != want) { printf("t_vs8_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_3_vs(__typeof__((vs8){0} < (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a < s; }
static void t_vs8_3_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vs8_3_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vs8_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_3_sv(__typeof__((short)1 < (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s < a; }
static void t_vs8_3_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vs8_3_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vs8_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_4_vs(__typeof__((vs8){0} >= (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a >= s; }
static void t_vs8_4_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vs8_4_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vs8_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_4_sv(__typeof__((short)1 >= (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s >= a; }
static void t_vs8_4_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vs8_4_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vs8_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_5_vs(__typeof__((vs8){0} == (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a == s; }
static void t_vs8_5_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vs8_5_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vs8_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_5_sv(__typeof__((short)1 == (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s == a; }
static void t_vs8_5_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vs8_5_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vs8_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_6_vs(__typeof__((vs8){0} & (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a & s; }
static void t_vs8_6_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vs8_6_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(a[i] & s);
        if (r[i] != want) { printf("t_vs8_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_6_sv(__typeof__((short)1 & (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s & a; }
static void t_vs8_6_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vs8_6_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(s & a[i]);
        if (r[i] != want) { printf("t_vs8_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_7_vs(__typeof__((vs8){0} | (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a | s; }
static void t_vs8_7_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vs8_7_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(a[i] | s);
        if (r[i] != want) { printf("t_vs8_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_7_sv(__typeof__((short)1 | (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s | a; }
static void t_vs8_7_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vs8_7_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(s | a[i]);
        if (r[i] != want) { printf("t_vs8_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_8_vs(__typeof__((vs8){0} ^ (short)1) *r, vs8 *p, short s) { vs8 a = *p; *r = a ^ s; }
static void t_vs8_8_vs(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vs8_8_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(a[i] ^ s);
        if (r[i] != want) { printf("t_vs8_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs8_8_sv(__typeof__((short)1 ^ (vs8){0}) *r, vs8 *p, short s) { vs8 a = *p; *r = s ^ a; }
static void t_vs8_8_sv(void) {
    vs8 a; short s = (short)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vs8_8_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        short want = (short)(s ^ a[i]);
        if (r[i] != want) { printf("t_vs8_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef short vs16 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vs16_0_vs(__typeof__((vs16){0} + (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a + s; }
static void t_vs16_0_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vs16_0_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(a[i] + s);
        if (r[i] != want) { printf("t_vs16_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_0_sv(__typeof__((short)1 + (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s + a; }
static void t_vs16_0_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vs16_0_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(s + a[i]);
        if (r[i] != want) { printf("t_vs16_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_1_vs(__typeof__((vs16){0} - (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a - s; }
static void t_vs16_1_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vs16_1_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(a[i] - s);
        if (r[i] != want) { printf("t_vs16_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_1_sv(__typeof__((short)1 - (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s - a; }
static void t_vs16_1_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vs16_1_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(s - a[i]);
        if (r[i] != want) { printf("t_vs16_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_2_vs(__typeof__((vs16){0} * (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a * s; }
static void t_vs16_2_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vs16_2_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(a[i] * s);
        if (r[i] != want) { printf("t_vs16_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_2_sv(__typeof__((short)1 * (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s * a; }
static void t_vs16_2_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vs16_2_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(s * a[i]);
        if (r[i] != want) { printf("t_vs16_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_3_vs(__typeof__((vs16){0} < (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a < s; }
static void t_vs16_3_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vs16_3_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vs16_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_3_sv(__typeof__((short)1 < (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s < a; }
static void t_vs16_3_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vs16_3_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vs16_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_4_vs(__typeof__((vs16){0} >= (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a >= s; }
static void t_vs16_4_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vs16_4_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vs16_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_4_sv(__typeof__((short)1 >= (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s >= a; }
static void t_vs16_4_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vs16_4_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vs16_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_5_vs(__typeof__((vs16){0} == (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a == s; }
static void t_vs16_5_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vs16_5_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vs16_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_5_sv(__typeof__((short)1 == (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s == a; }
static void t_vs16_5_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vs16_5_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vs16_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_6_vs(__typeof__((vs16){0} & (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a & s; }
static void t_vs16_6_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vs16_6_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(a[i] & s);
        if (r[i] != want) { printf("t_vs16_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_6_sv(__typeof__((short)1 & (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s & a; }
static void t_vs16_6_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vs16_6_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(s & a[i]);
        if (r[i] != want) { printf("t_vs16_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_7_vs(__typeof__((vs16){0} | (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a | s; }
static void t_vs16_7_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vs16_7_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(a[i] | s);
        if (r[i] != want) { printf("t_vs16_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_7_sv(__typeof__((short)1 | (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s | a; }
static void t_vs16_7_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vs16_7_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(s | a[i]);
        if (r[i] != want) { printf("t_vs16_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_8_vs(__typeof__((vs16){0} ^ (short)1) *r, vs16 *p, short s) { vs16 a = *p; *r = a ^ s; }
static void t_vs16_8_vs(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vs16_8_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(a[i] ^ s);
        if (r[i] != want) { printf("t_vs16_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs16_8_sv(__typeof__((short)1 ^ (vs16){0}) *r, vs16 *p, short s) { vs16 a = *p; *r = s ^ a; }
static void t_vs16_8_sv(void) {
    vs16 a; short s = (short)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vs16_8_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        short want = (short)(s ^ a[i]);
        if (r[i] != want) { printf("t_vs16_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef short vs32 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vs32_0_vs(__typeof__((vs32){0} + (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a + s; }
static void t_vs32_0_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vs32_0_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(a[i] + s);
        if (r[i] != want) { printf("t_vs32_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_0_sv(__typeof__((short)1 + (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s + a; }
static void t_vs32_0_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vs32_0_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(s + a[i]);
        if (r[i] != want) { printf("t_vs32_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_1_vs(__typeof__((vs32){0} - (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a - s; }
static void t_vs32_1_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vs32_1_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(a[i] - s);
        if (r[i] != want) { printf("t_vs32_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_1_sv(__typeof__((short)1 - (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s - a; }
static void t_vs32_1_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vs32_1_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(s - a[i]);
        if (r[i] != want) { printf("t_vs32_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_2_vs(__typeof__((vs32){0} * (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a * s; }
static void t_vs32_2_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vs32_2_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(a[i] * s);
        if (r[i] != want) { printf("t_vs32_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_2_sv(__typeof__((short)1 * (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s * a; }
static void t_vs32_2_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vs32_2_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(s * a[i]);
        if (r[i] != want) { printf("t_vs32_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_3_vs(__typeof__((vs32){0} < (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a < s; }
static void t_vs32_3_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vs32_3_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vs32_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_3_sv(__typeof__((short)1 < (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s < a; }
static void t_vs32_3_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vs32_3_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vs32_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_4_vs(__typeof__((vs32){0} >= (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a >= s; }
static void t_vs32_4_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vs32_4_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vs32_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_4_sv(__typeof__((short)1 >= (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s >= a; }
static void t_vs32_4_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vs32_4_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vs32_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_5_vs(__typeof__((vs32){0} == (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a == s; }
static void t_vs32_5_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vs32_5_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vs32_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_5_sv(__typeof__((short)1 == (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s == a; }
static void t_vs32_5_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vs32_5_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vs32_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_6_vs(__typeof__((vs32){0} & (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a & s; }
static void t_vs32_6_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vs32_6_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(a[i] & s);
        if (r[i] != want) { printf("t_vs32_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_6_sv(__typeof__((short)1 & (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s & a; }
static void t_vs32_6_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vs32_6_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(s & a[i]);
        if (r[i] != want) { printf("t_vs32_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_7_vs(__typeof__((vs32){0} | (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a | s; }
static void t_vs32_7_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vs32_7_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(a[i] | s);
        if (r[i] != want) { printf("t_vs32_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_7_sv(__typeof__((short)1 | (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s | a; }
static void t_vs32_7_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vs32_7_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(s | a[i]);
        if (r[i] != want) { printf("t_vs32_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_8_vs(__typeof__((vs32){0} ^ (short)1) *r, vs32 *p, short s) { vs32 a = *p; *r = a ^ s; }
static void t_vs32_8_vs(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vs32_8_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(a[i] ^ s);
        if (r[i] != want) { printf("t_vs32_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vs32_8_sv(__typeof__((short)1 ^ (vs32){0}) *r, vs32 *p, short s) { vs32 a = *p; *r = s ^ a; }
static void t_vs32_8_sv(void) {
    vs32 a; short s = (short)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (short)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vs32_8_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        short want = (short)(s ^ a[i]);
        if (r[i] != want) { printf("t_vs32_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef unsigned char vc16 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vc16_0_vs(__typeof__((vc16){0} + (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a + s; }
static void t_vc16_0_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vc16_0_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(a[i] + s);
        if (r[i] != want) { printf("t_vc16_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_0_sv(__typeof__((unsigned char)1 + (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s + a; }
static void t_vc16_0_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vc16_0_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(s + a[i]);
        if (r[i] != want) { printf("t_vc16_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_1_vs(__typeof__((vc16){0} - (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a - s; }
static void t_vc16_1_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vc16_1_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(a[i] - s);
        if (r[i] != want) { printf("t_vc16_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_1_sv(__typeof__((unsigned char)1 - (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s - a; }
static void t_vc16_1_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vc16_1_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(s - a[i]);
        if (r[i] != want) { printf("t_vc16_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_2_vs(__typeof__((vc16){0} * (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a * s; }
static void t_vc16_2_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vc16_2_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(a[i] * s);
        if (r[i] != want) { printf("t_vc16_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_2_sv(__typeof__((unsigned char)1 * (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s * a; }
static void t_vc16_2_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vc16_2_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(s * a[i]);
        if (r[i] != want) { printf("t_vc16_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_3_vs(__typeof__((vc16){0} < (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a < s; }
static void t_vc16_3_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vc16_3_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vc16_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_3_sv(__typeof__((unsigned char)1 < (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s < a; }
static void t_vc16_3_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vc16_3_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vc16_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_4_vs(__typeof__((vc16){0} >= (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a >= s; }
static void t_vc16_4_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vc16_4_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vc16_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_4_sv(__typeof__((unsigned char)1 >= (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s >= a; }
static void t_vc16_4_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vc16_4_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vc16_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_5_vs(__typeof__((vc16){0} == (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a == s; }
static void t_vc16_5_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vc16_5_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vc16_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_5_sv(__typeof__((unsigned char)1 == (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s == a; }
static void t_vc16_5_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vc16_5_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vc16_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_6_vs(__typeof__((vc16){0} & (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a & s; }
static void t_vc16_6_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vc16_6_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(a[i] & s);
        if (r[i] != want) { printf("t_vc16_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_6_sv(__typeof__((unsigned char)1 & (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s & a; }
static void t_vc16_6_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vc16_6_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(s & a[i]);
        if (r[i] != want) { printf("t_vc16_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_7_vs(__typeof__((vc16){0} | (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a | s; }
static void t_vc16_7_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vc16_7_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(a[i] | s);
        if (r[i] != want) { printf("t_vc16_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_7_sv(__typeof__((unsigned char)1 | (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s | a; }
static void t_vc16_7_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vc16_7_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(s | a[i]);
        if (r[i] != want) { printf("t_vc16_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_8_vs(__typeof__((vc16){0} ^ (unsigned char)1) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = a ^ s; }
static void t_vc16_8_vs(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vc16_8_vs(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(a[i] ^ s);
        if (r[i] != want) { printf("t_vc16_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc16_8_sv(__typeof__((unsigned char)1 ^ (vc16){0}) *r, vc16 *p, unsigned char s) { vc16 a = *p; *r = s ^ a; }
static void t_vc16_8_sv(void) {
    vc16 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 16; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vc16_8_sv(&r, &a, s);
    for (int i = 0; i < 16; i++) {
        unsigned char want = (unsigned char)(s ^ a[i]);
        if (r[i] != want) { printf("t_vc16_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef unsigned char vc32 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vc32_0_vs(__typeof__((vc32){0} + (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a + s; }
static void t_vc32_0_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vc32_0_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(a[i] + s);
        if (r[i] != want) { printf("t_vc32_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_0_sv(__typeof__((unsigned char)1 + (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s + a; }
static void t_vc32_0_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vc32_0_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(s + a[i]);
        if (r[i] != want) { printf("t_vc32_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_1_vs(__typeof__((vc32){0} - (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a - s; }
static void t_vc32_1_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vc32_1_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(a[i] - s);
        if (r[i] != want) { printf("t_vc32_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_1_sv(__typeof__((unsigned char)1 - (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s - a; }
static void t_vc32_1_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vc32_1_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(s - a[i]);
        if (r[i] != want) { printf("t_vc32_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_2_vs(__typeof__((vc32){0} * (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a * s; }
static void t_vc32_2_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vc32_2_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(a[i] * s);
        if (r[i] != want) { printf("t_vc32_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_2_sv(__typeof__((unsigned char)1 * (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s * a; }
static void t_vc32_2_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vc32_2_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(s * a[i]);
        if (r[i] != want) { printf("t_vc32_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_3_vs(__typeof__((vc32){0} < (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a < s; }
static void t_vc32_3_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vc32_3_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vc32_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_3_sv(__typeof__((unsigned char)1 < (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s < a; }
static void t_vc32_3_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vc32_3_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vc32_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_4_vs(__typeof__((vc32){0} >= (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a >= s; }
static void t_vc32_4_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vc32_4_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vc32_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_4_sv(__typeof__((unsigned char)1 >= (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s >= a; }
static void t_vc32_4_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vc32_4_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vc32_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_5_vs(__typeof__((vc32){0} == (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a == s; }
static void t_vc32_5_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vc32_5_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vc32_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_5_sv(__typeof__((unsigned char)1 == (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s == a; }
static void t_vc32_5_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vc32_5_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vc32_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_6_vs(__typeof__((vc32){0} & (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a & s; }
static void t_vc32_6_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vc32_6_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(a[i] & s);
        if (r[i] != want) { printf("t_vc32_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_6_sv(__typeof__((unsigned char)1 & (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s & a; }
static void t_vc32_6_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vc32_6_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(s & a[i]);
        if (r[i] != want) { printf("t_vc32_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_7_vs(__typeof__((vc32){0} | (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a | s; }
static void t_vc32_7_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vc32_7_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(a[i] | s);
        if (r[i] != want) { printf("t_vc32_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_7_sv(__typeof__((unsigned char)1 | (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s | a; }
static void t_vc32_7_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vc32_7_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(s | a[i]);
        if (r[i] != want) { printf("t_vc32_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_8_vs(__typeof__((vc32){0} ^ (unsigned char)1) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = a ^ s; }
static void t_vc32_8_vs(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vc32_8_vs(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(a[i] ^ s);
        if (r[i] != want) { printf("t_vc32_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc32_8_sv(__typeof__((unsigned char)1 ^ (vc32){0}) *r, vc32 *p, unsigned char s) { vc32 a = *p; *r = s ^ a; }
static void t_vc32_8_sv(void) {
    vc32 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 32; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vc32_8_sv(&r, &a, s);
    for (int i = 0; i < 32; i++) {
        unsigned char want = (unsigned char)(s ^ a[i]);
        if (r[i] != want) { printf("t_vc32_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef unsigned char vc64 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vc64_0_vs(__typeof__((vc64){0} + (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a + s; }
static void t_vc64_0_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vc64_0_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(a[i] + s);
        if (r[i] != want) { printf("t_vc64_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_0_sv(__typeof__((unsigned char)1 + (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s + a; }
static void t_vc64_0_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vc64_0_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(s + a[i]);
        if (r[i] != want) { printf("t_vc64_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_1_vs(__typeof__((vc64){0} - (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a - s; }
static void t_vc64_1_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vc64_1_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(a[i] - s);
        if (r[i] != want) { printf("t_vc64_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_1_sv(__typeof__((unsigned char)1 - (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s - a; }
static void t_vc64_1_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vc64_1_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(s - a[i]);
        if (r[i] != want) { printf("t_vc64_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_2_vs(__typeof__((vc64){0} * (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a * s; }
static void t_vc64_2_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vc64_2_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(a[i] * s);
        if (r[i] != want) { printf("t_vc64_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_2_sv(__typeof__((unsigned char)1 * (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s * a; }
static void t_vc64_2_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vc64_2_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(s * a[i]);
        if (r[i] != want) { printf("t_vc64_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_3_vs(__typeof__((vc64){0} < (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a < s; }
static void t_vc64_3_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vc64_3_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vc64_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_3_sv(__typeof__((unsigned char)1 < (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s < a; }
static void t_vc64_3_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vc64_3_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vc64_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_4_vs(__typeof__((vc64){0} >= (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a >= s; }
static void t_vc64_4_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vc64_4_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vc64_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_4_sv(__typeof__((unsigned char)1 >= (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s >= a; }
static void t_vc64_4_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vc64_4_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vc64_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_5_vs(__typeof__((vc64){0} == (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a == s; }
static void t_vc64_5_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vc64_5_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vc64_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_5_sv(__typeof__((unsigned char)1 == (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s == a; }
static void t_vc64_5_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vc64_5_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vc64_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_6_vs(__typeof__((vc64){0} & (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a & s; }
static void t_vc64_6_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vc64_6_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(a[i] & s);
        if (r[i] != want) { printf("t_vc64_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_6_sv(__typeof__((unsigned char)1 & (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s & a; }
static void t_vc64_6_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vc64_6_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(s & a[i]);
        if (r[i] != want) { printf("t_vc64_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_7_vs(__typeof__((vc64){0} | (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a | s; }
static void t_vc64_7_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vc64_7_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(a[i] | s);
        if (r[i] != want) { printf("t_vc64_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_7_sv(__typeof__((unsigned char)1 | (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s | a; }
static void t_vc64_7_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vc64_7_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(s | a[i]);
        if (r[i] != want) { printf("t_vc64_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_8_vs(__typeof__((vc64){0} ^ (unsigned char)1) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = a ^ s; }
static void t_vc64_8_vs(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vc64_8_vs(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(a[i] ^ s);
        if (r[i] != want) { printf("t_vc64_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vc64_8_sv(__typeof__((unsigned char)1 ^ (vc64){0}) *r, vc64 *p, unsigned char s) { vc64 a = *p; *r = s ^ a; }
static void t_vc64_8_sv(void) {
    vc64 a; unsigned char s = (unsigned char)(3 + zero);
    for (int i = 0; i < 64; i++) a[i] = (unsigned char)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vc64_8_sv(&r, &a, s);
    for (int i = 0; i < 64; i++) {
        unsigned char want = (unsigned char)(s ^ a[i]);
        if (r[i] != want) { printf("t_vc64_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef long long vl2 __attribute__((vector_size(16)));
__attribute__((noinline)) static void op_t_vl2_0_vs(__typeof__((vl2){0} + (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a + s; }
static void t_vl2_0_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vl2_0_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(a[i] + s);
        if (r[i] != want) { printf("t_vl2_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_0_sv(__typeof__((long long)1 + (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s + a; }
static void t_vl2_0_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vl2_0_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(s + a[i]);
        if (r[i] != want) { printf("t_vl2_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_1_vs(__typeof__((vl2){0} - (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a - s; }
static void t_vl2_1_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vl2_1_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(a[i] - s);
        if (r[i] != want) { printf("t_vl2_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_1_sv(__typeof__((long long)1 - (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s - a; }
static void t_vl2_1_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vl2_1_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(s - a[i]);
        if (r[i] != want) { printf("t_vl2_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_2_vs(__typeof__((vl2){0} * (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a * s; }
static void t_vl2_2_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vl2_2_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(a[i] * s);
        if (r[i] != want) { printf("t_vl2_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_2_sv(__typeof__((long long)1 * (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s * a; }
static void t_vl2_2_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vl2_2_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(s * a[i]);
        if (r[i] != want) { printf("t_vl2_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_3_vs(__typeof__((vl2){0} < (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a < s; }
static void t_vl2_3_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vl2_3_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vl2_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_3_sv(__typeof__((long long)1 < (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s < a; }
static void t_vl2_3_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vl2_3_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vl2_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_4_vs(__typeof__((vl2){0} >= (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a >= s; }
static void t_vl2_4_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vl2_4_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vl2_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_4_sv(__typeof__((long long)1 >= (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s >= a; }
static void t_vl2_4_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vl2_4_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vl2_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_5_vs(__typeof__((vl2){0} == (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a == s; }
static void t_vl2_5_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vl2_5_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vl2_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_5_sv(__typeof__((long long)1 == (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s == a; }
static void t_vl2_5_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vl2_5_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vl2_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_6_vs(__typeof__((vl2){0} & (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a & s; }
static void t_vl2_6_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vl2_6_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(a[i] & s);
        if (r[i] != want) { printf("t_vl2_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_6_sv(__typeof__((long long)1 & (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s & a; }
static void t_vl2_6_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vl2_6_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(s & a[i]);
        if (r[i] != want) { printf("t_vl2_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_7_vs(__typeof__((vl2){0} | (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a | s; }
static void t_vl2_7_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vl2_7_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(a[i] | s);
        if (r[i] != want) { printf("t_vl2_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_7_sv(__typeof__((long long)1 | (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s | a; }
static void t_vl2_7_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vl2_7_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(s | a[i]);
        if (r[i] != want) { printf("t_vl2_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_8_vs(__typeof__((vl2){0} ^ (long long)1) *r, vl2 *p, long long s) { vl2 a = *p; *r = a ^ s; }
static void t_vl2_8_vs(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vl2_8_vs(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(a[i] ^ s);
        if (r[i] != want) { printf("t_vl2_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl2_8_sv(__typeof__((long long)1 ^ (vl2){0}) *r, vl2 *p, long long s) { vl2 a = *p; *r = s ^ a; }
static void t_vl2_8_sv(void) {
    vl2 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 2; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vl2_8_sv(&r, &a, s);
    for (int i = 0; i < 2; i++) {
        long long want = (long long)(s ^ a[i]);
        if (r[i] != want) { printf("t_vl2_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef long long vl4 __attribute__((vector_size(32)));
__attribute__((noinline)) static void op_t_vl4_0_vs(__typeof__((vl4){0} + (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a + s; }
static void t_vl4_0_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vl4_0_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(a[i] + s);
        if (r[i] != want) { printf("t_vl4_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_0_sv(__typeof__((long long)1 + (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s + a; }
static void t_vl4_0_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vl4_0_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(s + a[i]);
        if (r[i] != want) { printf("t_vl4_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_1_vs(__typeof__((vl4){0} - (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a - s; }
static void t_vl4_1_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vl4_1_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(a[i] - s);
        if (r[i] != want) { printf("t_vl4_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_1_sv(__typeof__((long long)1 - (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s - a; }
static void t_vl4_1_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vl4_1_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(s - a[i]);
        if (r[i] != want) { printf("t_vl4_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_2_vs(__typeof__((vl4){0} * (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a * s; }
static void t_vl4_2_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vl4_2_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(a[i] * s);
        if (r[i] != want) { printf("t_vl4_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_2_sv(__typeof__((long long)1 * (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s * a; }
static void t_vl4_2_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vl4_2_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(s * a[i]);
        if (r[i] != want) { printf("t_vl4_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_3_vs(__typeof__((vl4){0} < (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a < s; }
static void t_vl4_3_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vl4_3_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vl4_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_3_sv(__typeof__((long long)1 < (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s < a; }
static void t_vl4_3_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vl4_3_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vl4_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_4_vs(__typeof__((vl4){0} >= (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a >= s; }
static void t_vl4_4_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vl4_4_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vl4_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_4_sv(__typeof__((long long)1 >= (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s >= a; }
static void t_vl4_4_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vl4_4_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vl4_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_5_vs(__typeof__((vl4){0} == (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a == s; }
static void t_vl4_5_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vl4_5_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vl4_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_5_sv(__typeof__((long long)1 == (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s == a; }
static void t_vl4_5_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vl4_5_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vl4_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_6_vs(__typeof__((vl4){0} & (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a & s; }
static void t_vl4_6_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vl4_6_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(a[i] & s);
        if (r[i] != want) { printf("t_vl4_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_6_sv(__typeof__((long long)1 & (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s & a; }
static void t_vl4_6_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vl4_6_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(s & a[i]);
        if (r[i] != want) { printf("t_vl4_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_7_vs(__typeof__((vl4){0} | (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a | s; }
static void t_vl4_7_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vl4_7_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(a[i] | s);
        if (r[i] != want) { printf("t_vl4_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_7_sv(__typeof__((long long)1 | (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s | a; }
static void t_vl4_7_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vl4_7_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(s | a[i]);
        if (r[i] != want) { printf("t_vl4_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_8_vs(__typeof__((vl4){0} ^ (long long)1) *r, vl4 *p, long long s) { vl4 a = *p; *r = a ^ s; }
static void t_vl4_8_vs(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vl4_8_vs(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(a[i] ^ s);
        if (r[i] != want) { printf("t_vl4_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl4_8_sv(__typeof__((long long)1 ^ (vl4){0}) *r, vl4 *p, long long s) { vl4 a = *p; *r = s ^ a; }
static void t_vl4_8_sv(void) {
    vl4 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 4; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vl4_8_sv(&r, &a, s);
    for (int i = 0; i < 4; i++) {
        long long want = (long long)(s ^ a[i]);
        if (r[i] != want) { printf("t_vl4_8_sv lane %d\n", i); failed = 1; break; }
    }
}
typedef long long vl8 __attribute__((vector_size(64)));
__attribute__((noinline)) static void op_t_vl8_0_vs(__typeof__((vl8){0} + (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a + s; }
static void t_vl8_0_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a + s) r; op_t_vl8_0_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(a[i] + s);
        if (r[i] != want) { printf("t_vl8_0_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_0_sv(__typeof__((long long)1 + (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s + a; }
static void t_vl8_0_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s + a) r; op_t_vl8_0_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(s + a[i]);
        if (r[i] != want) { printf("t_vl8_0_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_1_vs(__typeof__((vl8){0} - (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a - s; }
static void t_vl8_1_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a - s) r; op_t_vl8_1_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(a[i] - s);
        if (r[i] != want) { printf("t_vl8_1_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_1_sv(__typeof__((long long)1 - (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s - a; }
static void t_vl8_1_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s - a) r; op_t_vl8_1_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(s - a[i]);
        if (r[i] != want) { printf("t_vl8_1_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_2_vs(__typeof__((vl8){0} * (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a * s; }
static void t_vl8_2_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a * s) r; op_t_vl8_2_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(a[i] * s);
        if (r[i] != want) { printf("t_vl8_2_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_2_sv(__typeof__((long long)1 * (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s * a; }
static void t_vl8_2_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s * a) r; op_t_vl8_2_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(s * a[i]);
        if (r[i] != want) { printf("t_vl8_2_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_3_vs(__typeof__((vl8){0} < (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a < s; }
static void t_vl8_3_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a < s) r; op_t_vl8_3_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] < s);
        if ((r[i] != 0) != want) { printf("t_vl8_3_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_3_sv(__typeof__((long long)1 < (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s < a; }
static void t_vl8_3_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s < a) r; op_t_vl8_3_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s < a[i]);
        if ((r[i] != 0) != want) { printf("t_vl8_3_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_4_vs(__typeof__((vl8){0} >= (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a >= s; }
static void t_vl8_4_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a >= s) r; op_t_vl8_4_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] >= s);
        if ((r[i] != 0) != want) { printf("t_vl8_4_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_4_sv(__typeof__((long long)1 >= (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s >= a; }
static void t_vl8_4_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s >= a) r; op_t_vl8_4_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s >= a[i]);
        if ((r[i] != 0) != want) { printf("t_vl8_4_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_5_vs(__typeof__((vl8){0} == (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a == s; }
static void t_vl8_5_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a == s) r; op_t_vl8_5_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (a[i] == s);
        if ((r[i] != 0) != want) { printf("t_vl8_5_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_5_sv(__typeof__((long long)1 == (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s == a; }
static void t_vl8_5_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s == a) r; op_t_vl8_5_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        int want = (s == a[i]);
        if ((r[i] != 0) != want) { printf("t_vl8_5_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_6_vs(__typeof__((vl8){0} & (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a & s; }
static void t_vl8_6_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a & s) r; op_t_vl8_6_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(a[i] & s);
        if (r[i] != want) { printf("t_vl8_6_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_6_sv(__typeof__((long long)1 & (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s & a; }
static void t_vl8_6_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s & a) r; op_t_vl8_6_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(s & a[i]);
        if (r[i] != want) { printf("t_vl8_6_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_7_vs(__typeof__((vl8){0} | (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a | s; }
static void t_vl8_7_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a | s) r; op_t_vl8_7_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(a[i] | s);
        if (r[i] != want) { printf("t_vl8_7_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_7_sv(__typeof__((long long)1 | (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s | a; }
static void t_vl8_7_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s | a) r; op_t_vl8_7_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(s | a[i]);
        if (r[i] != want) { printf("t_vl8_7_sv lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_8_vs(__typeof__((vl8){0} ^ (long long)1) *r, vl8 *p, long long s) { vl8 a = *p; *r = a ^ s; }
static void t_vl8_8_vs(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(a ^ s) r; op_t_vl8_8_vs(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(a[i] ^ s);
        if (r[i] != want) { printf("t_vl8_8_vs lane %d\n", i); failed = 1; break; }
    }
}
__attribute__((noinline)) static void op_t_vl8_8_sv(__typeof__((long long)1 ^ (vl8){0}) *r, vl8 *p, long long s) { vl8 a = *p; *r = s ^ a; }
static void t_vl8_8_sv(void) {
    vl8 a; long long s = (long long)(3 + zero);
    for (int i = 0; i < 8; i++) a[i] = (long long)(i + 1 + zero);
    __typeof__(s ^ a) r; op_t_vl8_8_sv(&r, &a, s);
    for (int i = 0; i < 8; i++) {
        long long want = (long long)(s ^ a[i]);
        if (r[i] != want) { printf("t_vl8_8_sv lane %d\n", i); failed = 1; break; }
    }
}
int main(void) {t_vf4_0_vs();t_vf4_0_sv();t_vf4_1_vs();t_vf4_1_sv();t_vf4_2_vs();t_vf4_2_sv();t_vf4_3_vs();t_vf4_3_sv();t_vf4_4_vs();t_vf4_4_sv();t_vf4_5_vs();t_vf4_5_sv();t_vf4_6_vs();t_vf4_6_sv();t_vf8_0_vs();t_vf8_0_sv();t_vf8_1_vs();t_vf8_1_sv();t_vf8_2_vs();t_vf8_2_sv();t_vf8_3_vs();t_vf8_3_sv();t_vf8_4_vs();t_vf8_4_sv();t_vf8_5_vs();t_vf8_5_sv();t_vf8_6_vs();t_vf8_6_sv();t_vf16_0_vs();t_vf16_0_sv();t_vf16_1_vs();t_vf16_1_sv();t_vf16_2_vs();t_vf16_2_sv();t_vf16_3_vs();t_vf16_3_sv();t_vf16_4_vs();t_vf16_4_sv();t_vf16_5_vs();t_vf16_5_sv();t_vf16_6_vs();t_vf16_6_sv();t_vd2_0_vs();t_vd2_0_sv();t_vd2_1_vs();t_vd2_1_sv();t_vd2_2_vs();t_vd2_2_sv();t_vd2_3_vs();t_vd2_3_sv();t_vd2_4_vs();t_vd2_4_sv();t_vd2_5_vs();t_vd2_5_sv();t_vd2_6_vs();t_vd2_6_sv();t_vd4_0_vs();t_vd4_0_sv();t_vd4_1_vs();t_vd4_1_sv();t_vd4_2_vs();t_vd4_2_sv();t_vd4_3_vs();t_vd4_3_sv();t_vd4_4_vs();t_vd4_4_sv();t_vd4_5_vs();t_vd4_5_sv();t_vd4_6_vs();t_vd4_6_sv();t_vd8_0_vs();t_vd8_0_sv();t_vd8_1_vs();t_vd8_1_sv();t_vd8_2_vs();t_vd8_2_sv();t_vd8_3_vs();t_vd8_3_sv();t_vd8_4_vs();t_vd8_4_sv();t_vd8_5_vs();t_vd8_5_sv();t_vd8_6_vs();t_vd8_6_sv();t_vi4_0_vs();t_vi4_0_sv();t_vi4_1_vs();t_vi4_1_sv();t_vi4_2_vs();t_vi4_2_sv();t_vi4_3_vs();t_vi4_3_sv();t_vi4_4_vs();t_vi4_4_sv();t_vi4_5_vs();t_vi4_5_sv();t_vi4_6_vs();t_vi4_6_sv();t_vi4_7_vs();t_vi4_7_sv();t_vi4_8_vs();t_vi4_8_sv();t_vi8_0_vs();t_vi8_0_sv();t_vi8_1_vs();t_vi8_1_sv();t_vi8_2_vs();t_vi8_2_sv();t_vi8_3_vs();t_vi8_3_sv();t_vi8_4_vs();t_vi8_4_sv();t_vi8_5_vs();t_vi8_5_sv();t_vi8_6_vs();t_vi8_6_sv();t_vi8_7_vs();t_vi8_7_sv();t_vi8_8_vs();t_vi8_8_sv();t_vi16_0_vs();t_vi16_0_sv();t_vi16_1_vs();t_vi16_1_sv();t_vi16_2_vs();t_vi16_2_sv();t_vi16_3_vs();t_vi16_3_sv();t_vi16_4_vs();t_vi16_4_sv();t_vi16_5_vs();t_vi16_5_sv();t_vi16_6_vs();t_vi16_6_sv();t_vi16_7_vs();t_vi16_7_sv();t_vi16_8_vs();t_vi16_8_sv();t_vu4_0_vs();t_vu4_0_sv();t_vu4_1_vs();t_vu4_1_sv();t_vu4_2_vs();t_vu4_2_sv();t_vu4_3_vs();t_vu4_3_sv();t_vu4_4_vs();t_vu4_4_sv();t_vu4_5_vs();t_vu4_5_sv();t_vu4_6_vs();t_vu4_6_sv();t_vu4_7_vs();t_vu4_7_sv();t_vu4_8_vs();t_vu4_8_sv();t_vu8_0_vs();t_vu8_0_sv();t_vu8_1_vs();t_vu8_1_sv();t_vu8_2_vs();t_vu8_2_sv();t_vu8_3_vs();t_vu8_3_sv();t_vu8_4_vs();t_vu8_4_sv();t_vu8_5_vs();t_vu8_5_sv();t_vu8_6_vs();t_vu8_6_sv();t_vu8_7_vs();t_vu8_7_sv();t_vu8_8_vs();t_vu8_8_sv();t_vu16_0_vs();t_vu16_0_sv();t_vu16_1_vs();t_vu16_1_sv();t_vu16_2_vs();t_vu16_2_sv();t_vu16_3_vs();t_vu16_3_sv();t_vu16_4_vs();t_vu16_4_sv();t_vu16_5_vs();t_vu16_5_sv();t_vu16_6_vs();t_vu16_6_sv();t_vu16_7_vs();t_vu16_7_sv();t_vu16_8_vs();t_vu16_8_sv();t_vs8_0_vs();t_vs8_0_sv();t_vs8_1_vs();t_vs8_1_sv();t_vs8_2_vs();t_vs8_2_sv();t_vs8_3_vs();t_vs8_3_sv();t_vs8_4_vs();t_vs8_4_sv();t_vs8_5_vs();t_vs8_5_sv();t_vs8_6_vs();t_vs8_6_sv();t_vs8_7_vs();t_vs8_7_sv();t_vs8_8_vs();t_vs8_8_sv();t_vs16_0_vs();t_vs16_0_sv();t_vs16_1_vs();t_vs16_1_sv();t_vs16_2_vs();t_vs16_2_sv();t_vs16_3_vs();t_vs16_3_sv();t_vs16_4_vs();t_vs16_4_sv();t_vs16_5_vs();t_vs16_5_sv();t_vs16_6_vs();t_vs16_6_sv();t_vs16_7_vs();t_vs16_7_sv();t_vs16_8_vs();t_vs16_8_sv();t_vs32_0_vs();t_vs32_0_sv();t_vs32_1_vs();t_vs32_1_sv();t_vs32_2_vs();t_vs32_2_sv();t_vs32_3_vs();t_vs32_3_sv();t_vs32_4_vs();t_vs32_4_sv();t_vs32_5_vs();t_vs32_5_sv();t_vs32_6_vs();t_vs32_6_sv();t_vs32_7_vs();t_vs32_7_sv();t_vs32_8_vs();t_vs32_8_sv();t_vc16_0_vs();t_vc16_0_sv();t_vc16_1_vs();t_vc16_1_sv();t_vc16_2_vs();t_vc16_2_sv();t_vc16_3_vs();t_vc16_3_sv();t_vc16_4_vs();t_vc16_4_sv();t_vc16_5_vs();t_vc16_5_sv();t_vc16_6_vs();t_vc16_6_sv();t_vc16_7_vs();t_vc16_7_sv();t_vc16_8_vs();t_vc16_8_sv();t_vc32_0_vs();t_vc32_0_sv();t_vc32_1_vs();t_vc32_1_sv();t_vc32_2_vs();t_vc32_2_sv();t_vc32_3_vs();t_vc32_3_sv();t_vc32_4_vs();t_vc32_4_sv();t_vc32_5_vs();t_vc32_5_sv();t_vc32_6_vs();t_vc32_6_sv();t_vc32_7_vs();t_vc32_7_sv();t_vc32_8_vs();t_vc32_8_sv();t_vc64_0_vs();t_vc64_0_sv();t_vc64_1_vs();t_vc64_1_sv();t_vc64_2_vs();t_vc64_2_sv();t_vc64_3_vs();t_vc64_3_sv();t_vc64_4_vs();t_vc64_4_sv();t_vc64_5_vs();t_vc64_5_sv();t_vc64_6_vs();t_vc64_6_sv();t_vc64_7_vs();t_vc64_7_sv();t_vc64_8_vs();t_vc64_8_sv();t_vl2_0_vs();t_vl2_0_sv();t_vl2_1_vs();t_vl2_1_sv();t_vl2_2_vs();t_vl2_2_sv();t_vl2_3_vs();t_vl2_3_sv();t_vl2_4_vs();t_vl2_4_sv();t_vl2_5_vs();t_vl2_5_sv();t_vl2_6_vs();t_vl2_6_sv();t_vl2_7_vs();t_vl2_7_sv();t_vl2_8_vs();t_vl2_8_sv();t_vl4_0_vs();t_vl4_0_sv();t_vl4_1_vs();t_vl4_1_sv();t_vl4_2_vs();t_vl4_2_sv();t_vl4_3_vs();t_vl4_3_sv();t_vl4_4_vs();t_vl4_4_sv();t_vl4_5_vs();t_vl4_5_sv();t_vl4_6_vs();t_vl4_6_sv();t_vl4_7_vs();t_vl4_7_sv();t_vl4_8_vs();t_vl4_8_sv();t_vl8_0_vs();t_vl8_0_sv();t_vl8_1_vs();t_vl8_1_sv();t_vl8_2_vs();t_vl8_2_sv();t_vl8_3_vs();t_vl8_3_sv();t_vl8_4_vs();t_vl8_4_sv();t_vl8_5_vs();t_vl8_5_sv();t_vl8_6_vs();t_vl8_6_sv();t_vl8_7_vs();t_vl8_7_sv();t_vl8_8_vs();t_vl8_8_sv();printf("%d cases, %s\n", 354, failed ? "FAILED" : "ok"); return failed; }
