/* cxx-run-requires: cpu=aarch64 */
/* cxx-run-vflags: -fvir-cxx=only */
// [ext:gnu_asm_statements] asm goto (with outputs), register clobbers, floating and vector operands, matching, immediate and
// memory constraints
extern "C" int printf(const char *, ...);

typedef float F __attribute__((vector_size(16)));
typedef unsigned char B __attribute__((vector_size(16)));

static int nonzero(int x)
{
    asm goto("cbnz %w0, %l[yes]" ::"r"(x)::yes);
    return 0;
yes:
    return 1;
}

static int jump_with_output(int x)
{
    int r = -1;
    asm goto("add %w0, %w1, #1\n\tcbz %w1, %l2" : "=&r"(r) : "r"(x)::zero);
    return r;
zero:
    return r * 100;
}

static long clobbering(long x)
{
    long r;
    asm("mov x0, %1\n\t"
        "mov x19, x0\n\t"
        "fmov d8, x19\n\t"
        "fmov %0, d8"
        : "=r"(r)
        : "r"(x)
        : "x0", "x19", "d8", "memory", "cc");
    return r + x;
}

static double fused(double a, float b)
{
    double r;
    float s;
    asm("fadd %d0, %d1, %d1" : "=w"(r) : "w"(a));
    asm("fmul %s0, %s0, %s0" : "+w"(b));
    asm("fmov %w0, %s1" : "=r"(s) : "w"(b));
    return r + s;
}

static F twice(F v, B &bytes)
{
    F r;
    asm("fadd %0.4s, %1.4s, %1.4s" : "=w"(r) : "w"(v));
    asm("add %0.16b, %0.16b, %0.16b" : "+x"(bytes));
    return r;
}

constexpr int shift = 3;

static int constraints(int x, int *p)
{
    int r, z;
    asm("add %w0, %w0, #1" : "=r"(r) : "0"(x));
    asm("lsl %w0, %w0, %1" : "+r"(r) : "I"(shift));
    asm("add %w0, %w0, %w1" : "+r"(r) : "rI"(5000000));
    asm("add %w0, %w0, %w1" : "+r"(r) : "rI"(4));
    asm("mov %w0, %w1" : "=r"(z) : "rZ"(0));
    asm("str %w1, %0" : "=Q"(*p) : "r"(r + z));
    asm("ldr %w0, %1" : "=r"(r) : "m"(*p));
    return r;
}

int main()
{
    printf("%d %d\n", nonzero(0), nonzero(7));
    printf("%d %d\n", jump_with_output(0), jump_with_output(5));
    printf("%ld\n", clobbering(21));
    printf("%g\n", fused(1.5, 3));
    B b = {};
    for (int i = 0; i < 16; i++)
        b[i] = i;
    F v = twice(F{1, 2, 3, 4}, b);
    printf("%g %g %d %d\n", v[0], v[3], b[1], b[15]);
    int kept = 0;
    int constrained = constraints(2, &kept);
    printf("%d %d\n", constrained, kept);
}
