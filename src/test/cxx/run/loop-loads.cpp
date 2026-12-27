/* Loads that leave a loop, which may not run at all, and sums kept in memory: the loop's test at its
   end, behind one in front (rotate-loops, hoist-loop-loads, loop-carried-loads). */
extern "C" int printf(const char *, ...);
typedef float V __attribute__((vector_size(16)));
struct S { int n; float k; const float *p; int step; };

[[gnu::noinline]] float field(const S *s, const float *a) { float t = 0; for (int i = 0; i < s->n; i++) t += a[i] * s->k; return t; }
/* not run: the pointer behind the field is null and must not be read */
[[gnu::noinline]] float behind(const S *s) { float t = 1; for (int i = 0; i < s->n; i++) t += *s->p; return t; }
[[gnu::noinline]] void blur(float *out, const unsigned char *in, const float *w, int n, int m)
{
    for (int x = 0; x < n; x++) {
        float &sum = out[x];
        for (int i = 0; i < m; i++)
            sum += in[i] * w[i];
    }
}
/* the sum is one of the values read */
[[gnu::noinline]] void overlap(int *p, const int *q, int n) { for (int i = 0; i < n; i++) *p += q[i]; }
[[gnu::noinline]] void also_written(int *p, int *q, int n) { for (int i = 0; i < n; i++) { *p += i; q[i] ^= 3; } }
[[gnu::noinline]] int early(int *p, const int *q, int n, int stop)
{
    int i = 0;
    for (; i < n; i++) {
        *p += q[i];
        if (*p > stop)
            break;
    }
    return i;
}
[[gnu::noinline]] int skips(int *p, const int *q, const int *k, int n)
{
    int i = 0, r = 0;
    while (i < n) {
        if (q[i] & 1) {
            i += 2;
            continue;
        }
        r += *k * q[i];
        i++;
    }
    *p = i;
    return r;
}
[[gnu::noinline]] int sometimes(int *p, int n) { int r = 0; for (int i = 0; i < n; i++) { int t = *p; if (i % 3 == 0) *p = t + i; r = r * 3 + t; } return r; }
[[gnu::noinline]] int fibonacci(const int *one, int n) { int a = 0, b = 1; for (int i = 0; i < n; i++) { int t = a + b * *one; a = b; b = t; } return a; }
[[gnu::noinline]] void vectors(V *sum, const V *a, int n) { for (int i = 0; i < n; i++) *sum = *sum + a[i]; }
[[gnu::noinline]] int text(const char *s, const int *add) { int n = 0; while (*s) { n += *add; s++; } return n; }
[[gnu::noinline]] int nest(const int *k, int n, int m, int *total)
{
    int r = 0;
    for (int i = 0; i < n; i++)
        for (int j = i; j < m; j++) {
            *total += *k;
            r += i * j;
        }
    return r;
}
[[gnu::noinline]] int volatiles(volatile int *p, int n) { int r = 0; for (int i = 0; i < n; i++) { *p = *p + 1; r += *p; } return r; }
[[gnu::noinline]] unsigned bytes(unsigned char *p, int n) { for (int i = 0; i < n; i++) *p += 77; return *p; }
/* the last value of the counter and of the sum, both read behind */
[[gnu::noinline]] int both(const int *k, int n, int *out) { int i, s = 5; for (i = 0; i < n; i += 2) s = s * *k + i; *out = i; return s; }

int main()
{
    const float a[] = {1, 2, 3, 4, 5, 6, 7};
    const unsigned char in[] = {1, 20, 255, 0, 9, 7, 3};
    const V v[] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {-1, -2, -3, -4}};
    for (int n = 0; n < 8; n++) {
        const float two = 2;
        const S s = {n, 1.5f, n ? &two : nullptr, 1};
        float out[4] = {1, 2, 3, 4};
        int q[8] = {4, 2, 6, 3, 8, 10, 5, 12}, k = n + 1, p = 1, total = 0, last = 0;
        blur(out, in, a, 3, n);
        printf("%g %g %g %g %g|", (double)field(&s, a), (double)behind(&s), (double)out[0], (double)out[2], (double)out[3]);
        overlap(&p, q, n);
        printf("%d ", p);
        overlap(&q[2], q, n);
        also_written(&q[1], q, n);
        printf("%d %d %d ", q[1], q[2], q[7]);
        p = 0;
        printf("%d ", early(&p, q, n, 25));
        printf("%d %d ", p, skips(&p, q, &k, n));
        printf("%d %d %d|", p, sometimes(&p, n), p);
        V sum = {1, 1, 1, 1};
        vectors(&sum, v, n % 4);
        volatile int w = 3;
        unsigned char b = 250;
        printf("%d %g %g %d %d %d ", fibonacci(&k, n), (double)sum[0], (double)sum[3], text("loop" + n % 5, &k), nest(&k, n, 6, &total), total);
        const int wide = volatiles(&w, n);
        const int s2 = both(&k, n, &last);
        printf("%d %d %u %d %d\n", wide, w, bytes(&b, n), s2, last);
    }
}
