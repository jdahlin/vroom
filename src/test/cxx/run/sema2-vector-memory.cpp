//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
/* [ext:gnu_attributes] aligned: vectors read and written through pointers to
   a typedef-name of a weaker alignment and in packed classes, which an
   aligned move would trap on; [ext:gnu_asm_statements]: vectors in vector
   registers */
extern "C" int printf(const char *, ...);
extern "C" void *memcpy(void *, const void *, unsigned long);
typedef long long m __attribute__((vector_size(16), aligned(16)));
typedef long long mu __attribute__((vector_size(16), aligned(1)));
typedef int v4 __attribute__((vector_size(16)));
typedef float f4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));
struct __attribute__((packed)) held {
    mu v;
};
struct __attribute__((packed)) odd {
    char c;
    v4 v;
};
__attribute__((noinline)) m load(const mu *p)
{
    return ((const held *)p)->v;
}
__attribute__((noinline)) m load2(const mu *p)
{
    return *p;
}
__attribute__((noinline)) m load3(const mu *p, int i)
{
    return p[i];
}
__attribute__((noinline)) void store(mu *p, m v)
{
    ((held *)p)->v = v;
}
__attribute__((noinline)) void store2(mu *p, m v)
{
    *p = v;
}
template <class T> __attribute__((noinline)) T gen(const T *p)
{
    return *p;
}
__attribute__((noinline)) m viaauto(const mu *p)
{
    auto q = p;
    return *q + q[1];
}
int main()
{
    alignas(16) char buf[64];
    for (int i = 0; i < 64; i++)
        buf[i] = i;
    auto *p = (const m *)(buf + 1);
    auto *q = (m *)(buf + 3);
    m a = load(p);
    printf("%llx %llx\n", a[0], a[1]);
    a = load2(p);
    printf("%llx %llx\n", a[0], a[1]);
    a = load3(p, 1);
    printf("%llx\n", a[0]);
    a = viaauto(p);
    printf("%llx\n", a[0]);
    store(q, a);
    store2((m *)(buf + 21), a);
    for (int i = 0; i < 64; i++)
        printf("%x ", buf[i] & 255);
    printf("\n");
    odd o;
    o.c = 1;
    v4 z = {1, 2, 3, 4};
    o.v = z;
    o.v += z;
    o.v[2] = 9;
    v4 y = o.v * 2;
    printf("%d %d %d %d %d\n", y[0], y[1], y[2], y[3], (int)sizeof(o));
    /* z = {1, 2, 3, 4}, y = {4, 8, 24, 16} */
    v4 r;
#ifdef __x86_64__
    asm("paddd %2,%0" : "=x"(r) : "0"(z), "x"(y));
    if (r[0] != 5 || r[3] != 20)
        return 1;
    asm("paddd %1,%0" : "+x"(r) : "x"(z));
    f4 f = {1, 2, 3, 4};
    asm("addps %0,%0" : "+x"(f));
    if (f[3] != 8)
        return 2;
    v4 stored;
    asm("movdqa %1,%0" : "=m"(stored) : "x"(z));
    if (stored[2] != 3)
        return 3;
    d2 d;
    asm("cvtps2pd %1,%0" : "=x"(d) : "m"(f));
    if (d[1] != 4)
        return 4;
    v4 early;
    asm("pxor %%xmm0,%%xmm0; paddd %1,%0"
        : "=&x"(early)
        : "x"(z), "0"(z)
        : "xmm0");
    if (early[2] != 6)
        return 5;
#else
    asm("add %0.4s,%1.4s,%2.4s" : "=w"(r) : "w"(z), "w"(y));
    if (r[0] != 5 || r[3] != 20)
        return 1;
    asm("add %0.4s,%0.4s,%1.4s" : "+w"(r) : "w"(z));
#endif
    printf("%d %d\n", r[0], r[3]);
}
