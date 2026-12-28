//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
//% flags -std=c++14
/* Asm operands bound to registers the allocator may not hold (r11 the
   lowering's scratch, r12 a realigned frame's base; x17, x30). */
#if defined(__x86_64__)
#define SCRATCH "r11"
#define FRAME "r12"
#define ADD5(OUT, IN) asm("leaq 5(%1), %0" : "=r"(OUT) : "r"(IN))
#else
#define SCRATCH "x17"
#define FRAME "x30"
#define ADD5(OUT, IN) asm("add %0, %1, #5" : "=r"(OUT) : "r"(IN))
#endif

extern "C" int printf(const char *, ...);
using u = unsigned long long;

__attribute__((noinline)) void fill(u *p, u x)
{
    for (int i = 0; i < 8; i++)
        p[i] = x + i;
}
__attribute__((noinline)) u output(u x, u *p)
{
    register u r asm(SCRATCH);
    ADD5(r, x);
    u q = __atomic_fetch_add(p, x, __ATOMIC_SEQ_CST);
    return r + q + r / x * 100 + r % 4;
}
__attribute__((noinline)) u frame(u x)
{
    alignas(64) u a[8];
    u q;
    fill(a, x);
    register u in asm(FRAME) = x;
    ADD5(q, in);
    register u out asm(FRAME);
    ADD5(out, q);
    fill(a, 1);
    return a[1] + a[7] + q * out;
}

int main()
{
    u word = 7;
    printf("%llu\n", output(10, &word));
    printf("%llu\n", frame(10));
}
