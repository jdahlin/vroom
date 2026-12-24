// [ext:gnu_attributes] an always_inline function called through its address, written out or a template argument, is
// inlined at every level as clang does it: no symbol of its own is left (Skia's raster pipeline stages take the
// function of each lane as a template argument).
extern "C" int printf(const char *, ...);
#define INLINE __attribute__((always_inline)) static inline

INLINE void add(int *d, const int *s) { *d += *s * 3; }
INLINE void divide(int *d, const int *s) { *d = *s ? *d / *s : -1; }
INLINE void divide(unsigned *d, const unsigned *s) { *d = *s ? *d / *s : 0xffffffffu; }
INLINE int twice(int x) { return x * 2; }

template <typename T, void (*Apply)(T *, const T *)> void lanes(T *d, const T *s, int n)
{
    for (int i = 0; i < n; i++)
        Apply(d + i, s + i);
}
template <int (&F)(int)> int by_reference(int x) { return F(x) + (*F)(x + 1); }
template <auto F> int deduced(int x) { return F(x) - 1; }

struct Holder {
    template <void (*Apply)(int *, const int *)> static void run(int *d, int s) { Apply(d, &s); }
};

// one that calls itself through its address is still a call
__attribute__((always_inline)) inline int down(int n) { return n <= 0 ? 0 : n + (&down)(n - 1); }
int plain(int x) { return x - 7; }

int main()
{
    int a[4] = {10, 20, 30, 40}, b[4] = {3, 0, -7, 9};
    unsigned c[2] = {4000000000u, 9u}, d[2] = {3u, 0u};
    lanes<int, add>(a, b, 4);
    printf("%d %d %d %d\n", a[0], a[1], a[2], a[3]);
    lanes<int, &divide>(a, b, 4);
    printf("%d %d %d %d\n", a[0], a[1], a[2], a[3]);
    lanes<unsigned, &divide>(c, d, 2);
    printf("%u %u\n", c[0], c[1]);
    printf("%d %d %d\n", (&twice)(4), (*twice)(5), (**&twice)(6));
    printf("%d %d %d\n", by_reference<twice>(7), deduced<twice>(8), deduced<&plain>(9));
    Holder::run<add>(&a[1], 5);
    printf("%d %d\n", a[1], down(5));
}
