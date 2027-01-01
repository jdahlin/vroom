/* The vector operands of asm statements on arm64 are in registers the allocator chose: an operand read and written
   whose old value is read again, one value as two operands, a result nothing reads, more values than registers,
   values that live across a call, a clobbered register and a register variable. */
#include <stdio.h>
#include <string.h>

typedef unsigned int u4 __attribute__((vector_size(16)));

#ifdef __aarch64__
static inline u4 add(u4 a, u4 b)
{
    u4 r;
    __asm__("add %0.4s, %1.4s, %2.4s" : "=w"(r) : "w"(a), "w"(b));
    return r;
}
static inline u4 multiply_add(u4 a, u4 b, u4 c)
{
    __asm__("mla %0.4s, %1.4s, %2.4s" : "+w"(a) : "w"(b), "w"(c));
    return a;
}
static inline u4 insert_first(u4 a, u4 b)
{
    __asm__("ins %0.s[0], %1.s[0]" : "+w"(a) : "w"(b));
    return a;
}
static inline u4 shared(u4 a, u4 b)
{
    u4 r;
    __asm__("mla %0.4s, %2.4s, %2.4s" : "=w"(r) : "0"(a), "w"(b));
    return r;
}
static inline u4 early(u4 a, u4 b)
{
    u4 r;
    __asm__("movi %0.4s, #1\n\tmla %0.4s, %1.4s, %2.4s" : "=&w"(r) : "w"(a), "w"(b));
    return r;
}
static inline u4 clobbering(u4 a, u4 b)
{
    u4 r;
    __asm__("movi v0.4s, #7\n\tadd %0.4s, %1.4s, %2.4s\n\tadd %0.4s, %0.4s, v0.4s" : "=w"(r) : "w"(a), "w"(b) : "v0");
    return r;
}
static inline u4 two_results(u4 a, u4 b)
{
    u4 sum, difference;
    __asm__("add %0.4s, %2.4s, %3.4s\n\tsub %1.4s, %2.4s, %3.4s" : "=&w"(sum), "=&w"(difference) : "w"(a), "w"(b));
    return sum ^ difference;
}
static inline u4 bound(u4 a, u4 b)
{
    register u4 x __asm__("v3") = a;
    __asm__("add v3.4s, v3.4s, %1.4s" : "+w"(x) : "w"(b));
    return x;
}
static inline void unread(u4 a, u4 b)
{
    __asm__ volatile("mla %0.4s, %1.4s, %1.4s" : "+w"(a) : "w"(b));
    u4 r;
    __asm__ volatile("add %0.4s, %1.4s, %1.4s" : "=w"(r) : "w"(b));
}
static inline unsigned first(u4 a)
{
    unsigned r;
    __asm__("umov %w0, %1.s[0]" : "=r"(r) : "w"(a));
    return r;
}
#else
static inline u4 add(u4 a, u4 b) { return a + b; }
static inline u4 multiply_add(u4 a, u4 b, u4 c) { return a + b * c; }
static inline u4 insert_first(u4 a, u4 b) { a[0] = b[0]; return a; }
static inline u4 shared(u4 a, u4 b) { return a + b * b; }
static inline u4 early(u4 a, u4 b) { return a * b + 1; }
static inline u4 clobbering(u4 a, u4 b) { return a + b + 7; }
static inline u4 two_results(u4 a, u4 b) { return (a + b) ^ (a - b); }
static inline u4 bound(u4 a, u4 b) { return a + b; }
static inline void unread(u4 a, u4 b) { (void)a, (void)b; }
static inline unsigned first(u4 a) { return a[0]; }
#endif

static int failures;
__attribute__((noinline)) static void check(const char *name, u4 v, unsigned a, unsigned b, unsigned c, unsigned d)
{
    u4 want = {a, b, c, d};
    if (memcmp(&v, &want, sizeof v)) {
        printf("%s: %u %u %u %u\n", name, v[0], v[1], v[2], v[3]);
        failures++;
    }
}

/* the old value of the operand that is written is read after */
__attribute__((noinline)) static u4 old_value(u4 a, u4 b, u4 c)
{
    u4 m = multiply_add(a, b, c);
    return add(add(m, a), add(b, c));
}
__attribute__((noinline)) static u4 one_value_twice(u4 a) { return multiply_add(a, a, a); }
__attribute__((noinline)) static u4 written_last(u4 a, u4 b, u4 c) { return multiply_add(c, a, b); }
__attribute__((noinline)) static u4 dead(u4 a, u4 b)
{
    unread(a, b);
    return add(a, b);
}
__attribute__((noinline)) static u4 across_call(u4 a, u4 b)
{
    u4 s = add(a, b);
    check("call", a, 1, 2, 3, 4);
    return insert_first(add(s, a), b);
}
/* forty values live at once */
__attribute__((noinline)) static u4 many(const u4 *p, int n)
{
    u4 v[40], sum = {0};
    for (int i = 0; i < 40; i++)
        v[i] = p[i & 3];
    for (int k = 0; k < n; k++) {
#pragma GCC unroll 40
        for (int i = 0; i < 40; i++)
            v[i] = multiply_add(v[i], v[(i + 1) % 40], v[(i + 7) % 40]);
    }
    for (int i = 0; i < 40; i++)
        sum = add(sum, v[i]);
    return sum;
}
static u4 many_in_c(const u4 *p, int n)
{
    static volatile unsigned v[40][4];
    u4 sum = {0};
    for (int i = 0; i < 40; i++)
        for (int l = 0; l < 4; l++)
            v[i][l] = p[i & 3][l];
    for (int k = 0; k < n; k++)
        for (int i = 0; i < 40; i++)
            for (int l = 0; l < 4; l++)
                v[i][l] += v[(i + 1) % 40][l] * v[(i + 7) % 40][l];
    for (int i = 0; i < 40; i++)
        for (int l = 0; l < 4; l++)
            sum[l] += v[i][l];
    return sum;
}

int main(void)
{
    volatile u4 va = {1, 2, 3, 4}, vb = {10, 20, 30, 40}, vc = {5, 6, 7, 8};
    u4 a = va, b = vb, c = vc;
    check("old value", old_value(a, b, c), 67, 150, 253, 376);
    check("one value twice", one_value_twice(a), 2, 6, 12, 20);
    check("written last", written_last(a, b, c), 15, 46, 97, 168);
    check("dead", dead(a, b), 11, 22, 33, 44);
    check("across call", across_call(a, b), 10, 24, 36, 48);
    check("shared", add(shared(a, b), a), 102, 404, 906, 1608);
    check("early", add(early(a, b), a), 12, 43, 94, 165);
    check("clobbering", add(clobbering(a, b), a), 19, 31, 43, 55);
    check("two results", two_results(a, b), (11u ^ -9u), (22u ^ -18u), (33u ^ -27u), (44u ^ -36u));
    check("bound", add(bound(a, b), a), 12, 24, 36, 48);
    if (first(add(a, b)) != 11)
        failures++;
    u4 table[4] = {a, b, c, a};
    u4 want = many_in_c(table, 3);
    check("many", many(table, 3), want[0], want[1], want[2], want[3]);
    printf("%d failures\n", failures);
    return failures != 0;
}
