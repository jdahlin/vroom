// Loops over arrays of small records: the fields are taken apart and put together with shuffles.  Each is
// held against the same loop on volatile memory, which stays as it is written: for every count up to 35,
// in place, with fields swapped, with a record missing a field, and with arrays that overlap.
#define NOINLINE __attribute__((noinline))

struct P { float x, y; };
struct Q { float l, t, r, b; };
struct D { double re, im; };
struct I { int a, b, c, d; };

#define LOOPS(NAME, V)                                                                              \
    NOINLINE void NAME##_map(V P *o, const V P *p, int n)                                           \
    { for (int i = 0; i < n; i++) { float x = p[i].x, y = p[i].y; o[i].x = x * 2 + 1; o[i].y = y * 3 - 1; } } \
    NOINLINE void NAME##_each(V P *o, const V P *p, int n)                                          \
    { for (int i = 0; i < n; i++) { o[i].x = p[i].x * 2; o[i].y = p[i].y * 3; } }                   \
    NOINLINE void NAME##_swap(V P *p, int n)                                                        \
    { for (int i = 0; i < n; i++) { float x = p[i].x; p[i].x = p[i].y; p[i].y = x; } }              \
    NOINLINE void NAME##_reread(V P *p, int n)                                                      \
    { for (int i = 0; i < n; i++) { p[i].x = p[i].x + 1; p[i].y = p[i].y + p[i].x; } }              \
    NOINLINE void NAME##_quad(V Q *o, const V Q *q, int n)                                          \
    { for (int i = 0; i < n; i++) { float l = q[i].l, t = q[i].t, r = q[i].r, b = q[i].b;           \
          o[i].b = l + b; o[i].l = r - l; o[i].r = t * r; o[i].t = b - t; } }                       \
    NOINLINE void NAME##_ints(V I *o, const V I *q, int n)                                          \
    { for (int i = 0; i < n; i++) { int a = q[i].a, b = q[i].b, c = q[i].c, d = q[i].d;             \
          o[i].a = d - a; o[i].b = c ^ b; o[i].c = a + b; o[i].d = c & d; } }                       \
    NOINLINE void NAME##_complex(V D *o, const V D *p, const V D *q, int n)                         \
    { for (int i = 0; i < n; i++) { double a = p[i].re, b = p[i].im, c = q[i].re, d = q[i].im;      \
          o[i].re = a * c - b * d; o[i].im = a * d + b * c; } }                                     \
    NOINLINE void NAME##_three(V Q *o, const V Q *q, int n)                                         \
    { for (int i = 0; i < n; i++) { float l = q[i].l, t = q[i].t, r = q[i].r;                       \
          o[i].l = r * l + t; o[i].t = l * t + r; o[i].r = t * r + l; } }                           \
    NOINLINE void NAME##_crossing(V float *p, int n)                                                \
    { for (int i = 0; i < n; i++) { float x = p[2 * i + 1]; float y = p[2 * i + 2];                 \
          p[2 * i] = x * 2; p[2 * i + 1] = y * 3; } }                                               \
    NOINLINE void NAME##_ahead(V float *p, int n)                                                   \
    { for (int i = 0; i < n; i++) { float x = p[2 * i], y = p[2 * i + 1];                           \
          p[2 * i + 2] = x + 1; p[2 * i + 3] = y + 2; } }                                           \
    NOINLINE unsigned long NAME##_hits(const V Q *q, const Q &a, int n)                             \
    { unsigned long hits = 0;                                                                       \
      for (int i = 0; i < n; i++) { float l = q[i].l, t = q[i].t, r = q[i].r, b = q[i].b;           \
          l = a.l > l ? a.l : l; t = a.t > t ? a.t : t; r = a.r < r ? a.r : r; b = a.b < b ? a.b : b; \
          hits += l < r && t < b; }                                                                 \
      return hits; }                                                                                \
    NOINLINE int NAME##_outside(const V Q *q, const Q &a, int n)                                    \
    { int count = 0;                                                                                \
      for (int i = 0; i < n; i++) { float l = q[i].l, t = q[i].t, r = q[i].r, b = q[i].b;           \
          count += (r - l > a.l) || (b - t > a.t); }                                                \
      return count; }

// ... and records copied whole, in one access of 8 bytes, which the fields are taken from
struct N { int a, b; };
template <typename T> NOINLINE void copied_map(T *o, const T *p, int n, float a)
{
    for (int i = 0; i < n; i++) {
        const T from = p[i];
        o[i] = {from.x * a + 1, from.y + from.x * a};
    }
}
NOINLINE void copied_ints(N *o, const N *p, int n)
{
    for (int i = 0; i < n; i++) {
        const N from = p[i];
        o[i] = {from.a - from.b, from.a ^ from.b};
    }
}
NOINLINE void copied_map_slow(volatile float *o, const volatile float *p, int n, float a)
{
    for (int i = 0; i < n; i++) {
        const float x = p[2 * i], y = p[2 * i + 1];
        o[2 * i] = x * a + 1;
        o[2 * i + 1] = y + x * a;
    }
}
NOINLINE void copied_ints_slow(volatile int *o, const volatile int *p, int n)
{
    for (int i = 0; i < n; i++) {
        const int x = p[2 * i], y = p[2 * i + 1];
        o[2 * i] = static_cast<int>(static_cast<unsigned>(x) - static_cast<unsigned>(y));
        o[2 * i + 1] = x ^ y;
    }
}

#define NOTHING
LOOPS(fast, NOTHING)
LOOPS(slow, volatile)

constexpr int FLOATS = 200;
static float f[FLOATS], g[FLOATS], in[FLOATS];
static int fi[FLOATS], gi[FLOATS], ii[FLOATS];
static double fd[FLOATS], gd[FLOATS], id[FLOATS];

static void fill()
{
    unsigned s = 7;
    for (int i = 0; i < FLOATS; i++) {
        s = s * 1103515245u + 12345u;
        in[i] = f[i] = g[i] = static_cast<float>((s >> 9) % 97) - 40;
        ii[i] = fi[i] = gi[i] = static_cast<int>(s >> 4);
        id[i] = fd[i] = gd[i] = static_cast<double>((s >> 7) % 89) - 30;
    }
}
// (numbers that grow round by round end as NaN on both sides)
template <typename T> static bool alike(T a, T b) { return a == b || (a != a && b != b); }
static bool same()
{
    for (int i = 0; i < FLOATS; i++)
        if (!alike(f[i], g[i]) || fi[i] != gi[i] || !alike(fd[i], gd[i]))
            return false;
    return true;
}
template <typename T, typename U> static T *as(U *p) { return reinterpret_cast<T *>(p); }

int main()
{
    const Q box = {-10, -5, 20, 25};
#define CHECK(CODE, FAST, SLOW) fill(); fast_##FAST; slow_##SLOW; if (!same()) return CODE
    for (int n = 0; n <= 35; n++) {
        CHECK(1, map(as<P>(f), as<P>(in), n), map(as<P>(g), as<P>(in), n));
        CHECK(2, map(as<P>(f), as<P>(f), n), map(as<P>(g), as<P>(g), n));
        CHECK(3, map(as<P>(f + 2), as<P>(f), n), map(as<P>(g + 2), as<P>(g), n));
        CHECK(4, map(as<P>(f + 1), as<P>(f), n), map(as<P>(g + 1), as<P>(g), n));
        CHECK(5, map(as<P>(f), as<P>(f + 6), n), map(as<P>(g), as<P>(g + 6), n));
        CHECK(6, each(as<P>(f), as<P>(in), n), each(as<P>(g), as<P>(in), n));
        CHECK(7, each(as<P>(f + 1), as<P>(f), n), each(as<P>(g + 1), as<P>(g), n));
        CHECK(8, each(as<P>(f), as<P>(f), n), each(as<P>(g), as<P>(g), n));
        CHECK(9, swap(as<P>(f), n), swap(as<P>(g), n));
        CHECK(10, reread(as<P>(f), n), reread(as<P>(g), n));
        CHECK(11, quad(as<Q>(f), as<Q>(in), n), quad(as<Q>(g), as<Q>(in), n));
        CHECK(12, quad(as<Q>(f), as<Q>(f), n), quad(as<Q>(g), as<Q>(g), n));
        CHECK(13, quad(as<Q>(f + 3), as<Q>(f), n), quad(as<Q>(g + 3), as<Q>(g), n));
        CHECK(14, ints(as<I>(fi), as<I>(ii), n), ints(as<I>(gi), as<I>(ii), n));
        CHECK(15, complex(as<D>(fd), as<D>(id), as<D>(id + 9), n), complex(as<D>(gd), as<D>(id), as<D>(id + 9), n));
        CHECK(16, complex(as<D>(fd), as<D>(fd), as<D>(id), n), complex(as<D>(gd), as<D>(gd), as<D>(id), n));
        CHECK(17, three(as<Q>(f), as<Q>(in), n), three(as<Q>(g), as<Q>(in), n));
        CHECK(18, crossing(f, n), crossing(g, n));
        CHECK(19, ahead(f, n), ahead(g, n));
        constexpr int shifts[] = {0, 1, 2, 6};
        for (const int shift : shifts) {
            fill();
            copied_map(as<P>(f + shift), as<P>(f), n, 1.5f);
            copied_map_slow(g + shift, g, n, 1.5f);
            if (!same())
                return 22;
            fill();
            copied_ints(as<N>(fi + shift), as<N>(ii), n);
            copied_ints_slow(gi + shift, ii, n);
            if (!same())
                return 23;
        }
        fill();
        if (fast_hits(as<Q>(f), box, n) != slow_hits(as<Q>(g), box, n))
            return 20;
        if (fast_outside(as<Q>(f), box, n) != slow_outside(as<Q>(g), box, n))
            return 21;
    }
    return 0;
}
