/* [ext:gnu_attributes] vectors at odd addresses, through each way to name what a pointer to a
   typedef-name with a lower alignment points to.  An operation that has such a vector as its memory
   operand traps (SSE): the alignment is lost with the typedef-name, so nothing may claim more */
extern "C" int printf(const char *, ...);
typedef long long L2 __attribute__((vector_size(16)));
typedef long long L2_u __attribute__((vector_size(16), aligned(1)));
typedef float F4 __attribute__((vector_size(16)));
using F4_u [[gnu::vector_size(16), gnu::aligned(4)]] = float;
#define NOINLINE __attribute__((noinline))
struct Pointers {
    const L2_u *p;
};
NOINLINE L2 star(const L2_u *p, L2 a) { return a + *p; }
NOINLINE L2 subscript(const L2_u *p, L2 a, long i) { return a ^ p[i]; }
NOINLINE L2 automatic(const L2_u *p, L2 a) { auto q = p + 1; return a + *q; }
NOINLINE L2 reference(const L2_u *p, L2 a) { const auto &q = *p; return a - q; }
NOINLINE L2 member(const Pointers &s, L2 a) { return a & *s.p; }
NOINLINE L2 cast(const char *p, L2 a) { return a | *(const L2_u *)p; }
NOINLINE L2 loop(const L2_u *p, int n) { L2 s = {}; while (n--) s += *p++; return s; }
NOINLINE F4 floats(const F4_u *p, F4 a) { return a * *p; }
NOINLINE void in_place(L2_u *p, L2 a) { *p += a; }
static void show(const char *name, L2 v) { printf("%s %llx %llx\n", name, v[0], v[1]); }
int main()
{
    alignas(16) char bytes[80];
    alignas(16) float numbers[12];
    for (int i = 0; i < 80; i++)
        bytes[i] = (char)(i * 7);
    for (int i = 0; i < 12; i++)
        numbers[i] = i + 0.5f;
    const L2_u *p = (const L2_u *)(bytes + 3);
    L2 a = {0x1111, 0x2222};
    show("star", star(p, a));
    show("subscript", subscript(p, a, 2));
    show("automatic", automatic(p, a));
    show("reference", reference(p, a));
    show("member", member({p}, a));
    show("cast", cast(bytes + 5, a));
    show("loop", loop(p, 4));
    F4 f = floats((const F4_u *)(numbers + 1), F4{1, 2, 3, 4});
    printf("floats %g %g %g %g\n", f[0], f[1], f[2], f[3]);
    in_place((L2_u *)(bytes + 9), a);
    show("in place", star((L2_u *)(bytes + 9), L2{}));
}
