//% flags -fexceptions
// Two values compared as lanes in a loop are joined in front of it: one of them may be what a call
// that may throw returns, behind which its block has no place.
extern "C" int printf(const char *, ...);
struct R {
    float l, t, r, b;
};
__attribute__((noinline)) float g(int k)
{
    if (k == 13)
        throw 7;
    return static_cast<float>(k);
}
static inline float larger(float a, float b) { return a > b ? a : b; }
static inline float smaller(float a, float b) { return a < b ? a : b; }
__attribute__((noinline)) int f(const R *p, int n, int k, float r, float b)
{
    int c = 0;
    float l = g(k);
    try {
        float t = g(k + 1);
        for (int i = 0; i < n; i++) {
            float L = larger(p[i].l, l), T = larger(p[i].t, t), Q = smaller(p[i].r, r), B = smaller(p[i].b, b);
            if (L > Q || T > B)
                c += i + 1;
        }
    } catch (int e) {
        return -e;
    }
    return c;
}
int main()
{
    R a[] = {{0, 0, 9, 9}, {5, 0, 6, 1}, {8, 8, 9, 9}, {1, 1, 2, 2}};
    printf("%d %d %d\n", f(a, 4, 1, 7, 7), f(a, 4, 3, 9, 9), f(a, 4, 12, 9, 9));
}
