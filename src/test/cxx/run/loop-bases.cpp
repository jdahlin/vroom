/* Loops that index by the counter and a value from outside: sums, differences, constants, negative
   starts, several arrays and element sizes, down-counting, no round at all, and unsigned sums that wrap. */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
N float blur(const float *w, const unsigned char *c, int pad) { float s = 0; for (int i = -pad; i <= pad; ++i) s += w[pad + i] * c[i]; return s; }
N long back(const long *p, int n, int last) { long s = 0; for (int i = 0; i < n; i++) s = s * 3 + p[last - i]; return s; }
N long ahead(const short *p, int n, int off) { long s = 0; for (int i = 0; i < n; i++) s = s * 3 + p[i - off]; return s; }
N int stencil(const int *p, int n) { int s = 0; for (int i = 1; i < n - 1; i++) s += p[i - 1] * 2 + p[i] * 3 + p[i + 1]; return s; }
N void copy(int *d, const unsigned char *a, const double *b, int n, int x, int y) { for (int i = 0; i < n; i++) d[i + y] = a[i + x] + (int)b[x + i]; }
N int wraps(const int *p, unsigned n, unsigned x) { int s = 0; for (unsigned i = 0; i < n; i++) s = s * 5 + p[(i + x) & 0xffffffffu]; return s; }
N int down(const int *p, int n, int x) { int s = 0; for (int i = n; i > 0; i--) s = s * 7 + p[x + i]; return s; }
N int steps(const int *p, int n, int x) { int s = 0; for (int i = 0; i < n; i += 3) s = s * 7 + p[x + i] + p[i]; return s; }
N long wide(const int *p, long n, long x) { long s = 0; for (long i = 0; i < n; i++) s = s * 7 + p[x + i] - p[i]; return s; }
N int rows(const unsigned char *p, int w, int h, int x) { int s = 0; for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) s = s * 3 + p[r * w + c] + p[r * w + x]; return s; }
N int moving(int *const *p, int n, int x) { int s = 0; for (int i = 0; i < n; i++) s = s * 3 + p[i & 1][x + i]; return s; }
N int index_too(const int *p, int n, int x) { int s = 0; for (int i = 0; i < n; i++) { int k = x + i; s = s * 3 + p[k] * k; } return s; }
int main()
{
    float w[32]; unsigned char c[64]; long l[32]; short h[32]; int v[64], d[64] = {}; double b[32];
    for (int i = 0; i < 64; i++) { c[i] = i * 37; v[i] = i * i - 90; }
    for (int i = 0; i < 32; i++) { w[i] = i * 0.25f; l[i] = i * 11 - 7; h[i] = 100 - i * 9; b[i] = i * 1.5; }
    int *two[2] = {v, v + 20};
    for (int n = -1; n < 9; n++) {
        printf("%g %ld %ld %d ", blur(w, c + 20, n), back(l, n, 15), ahead(h + 9, n, 9), stencil(v, n));
        copy(d, c, b, n, 5, 11);
        printf("%d %d %d %d ", d[11], d[11 + (n < 0 ? 0 : n)], down(v, n, 3), steps(v, n, 4));
        printf("%d %ld %d %d %d\n", wraps(v + 4, n < 0 ? 0 : n, 0u), wide(v, n, 6), rows(c, n, 4, 2), moving(two, n, 7), index_too(v, n, 9));
    }
    printf("%d %ld\n", wraps(v, 3, 40), back(l + 20, 4, -9));
}
