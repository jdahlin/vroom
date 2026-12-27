// Division by 255 that rounds, of bytes, in 16-bit lanes: every source, weight and byte against
// the scalar one.
extern "C" int printf(const char *, ...);
typedef unsigned char u8;

__attribute__((noinline)) unsigned scalar(unsigned p) {
    return (p + 128) * 257 >> 16;
}
static inline u8 divided(unsigned p) { return (p + 128) * 257 >> 16; }
__attribute__((noinline)) void over(u8 *p, u8 s, int n) {
    for (int i = 0; i < n; i++)
        p[i] = s + divided((255 - s) * p[i]);
}
__attribute__((noinline)) void mix(u8 *p, const u8 *q, u8 t, int n) {
    for (int i = 0; i < n; i++)
        p[i] = divided((255 - t) * p[i] + t * q[i]);
}

int main() {
    u8 a[256], b[256];
    unsigned bad = 0, sum = 0;
    for (int s = 0; s < 256; s++)
        for (int o = 0; o < 256; o += 5) {
            for (int i = 0; i < 256; i++) {
                a[i] = i;
                b[i] = i + o;
            }
            over(a, s, 256);
            for (int i = 0; i < 256; i++) {
                bad += a[i] != (u8)(s + scalar((255 - s) * i));
                sum += a[i];
                a[i] = i;
            }
            mix(a, b, s, 256);
            for (int i = 0; i < 256; i++) {
                bad += a[i] != (u8)scalar((255 - s) * i + s * b[i]);
                sum += a[i];
            }
        }
    printf("%u %u\n", bad, sum);
}
