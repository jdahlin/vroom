/* One 4-byte lane of a vector in memory, twice in front of zeros: the load clears what is above its
   4 bytes, the copy to every lane fills it again. */
extern "C" int printf(const char *, ...);
typedef float F4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));

[[gnu::noinline]] static F4 floats(const F4 &v) { return F4{v[3], v[3], 0, 0}; }
[[gnu::noinline]] static I4 ints(const I4 &v) { return I4{v[2], v[2], 0, 0}; }
[[gnu::noinline]] static F4 one(const float *p) { return F4{*p, *p, 0, 0}; }
[[gnu::noinline]] static D2 wide(const D2 &v) { return D2{v[1], 0}; }

int main()
{
    const F4 f = {1, 2, 3, 4};
    const I4 i = {5, 6, 7, 8};
    const D2 d = {9, 10};
    const float x = 11;
    const F4 a = floats(f), c = one(&x);
    const I4 b = ints(i);
    const D2 e = wide(d);
    printf("%g %g %g %g\n", double(a[0]), double(a[1]), double(a[2]), double(a[3]));
    printf("%d %d %d %d\n", b[0], b[1], b[2], b[3]);
    printf("%g %g %g %g\n", double(c[0]), double(c[1]), double(c[2]), double(c[3]));
    printf("%g %g\n", e[0], e[1]);
}
