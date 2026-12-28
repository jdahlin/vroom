//% skip when=os:emscripten why=its assembly is x86-64's or arm64's
// The direct builder's asm statements: register, memory and immediate
// operands, in-out and several outputs, small classes, narrow types and
// x86-64's register letters.
//% flags -fvir-cxx=only
extern "C" int printf(const char *, ...);

#ifdef __x86_64__
#define ADD "mov %1, %0\n\tadd %2, %0"
#define ADD_IMMEDIATE "add %1, %0"
#define LOAD "mov %1, %0"
#define COPY "mov %1, %0"
#else
#define ADD "add %w0, %w1, %w2"
#define ADD_IMMEDIATE "add %w0, %w0, %1"
#define LOAD "ldr %w0, %1"
#define COPY "mov %w0, %w1"
#endif

struct Half {
    unsigned short bits;
};

int add(int a, int b)
{
    int r;
    asm(ADD : "=&r"(r) : "r"(a), "r"(b));
    return r;
}
int bump(int a)
{
    asm(ADD_IMMEDIATE : "+r"(a) : "i"(40) : "cc");
    return a;
}
int load(const int *p)
{
    int r;
    asm(LOAD : "=r"(r) : "m"(*p) : "memory");
    return r;
}
void two(int a, int b, int &x, int &y)
{
    asm("" : "+r"(a), "+r"(b));
    asm(COPY "\n" : "=r"(x) : "r"(a));
    asm(COPY : "=r"(y) : "r"(b));
}
int classes()
{
    Half h = {5};
    asm volatile("" : "+r"(h) : : "memory");
    Half m = {7};
    asm volatile("" : "+m"(m));
    short s = -3;
    asm volatile("" : "+r"(s));
    return h.bits * 100 + m.bits + s;
}
unsigned long long product(unsigned long long a, unsigned long long b)
{
#ifdef __x86_64__
    unsigned long long low, high;
    asm("mulq %3" : "=a"(low), "=d"(high) : "a"(a), "r"(b));
#else
    unsigned long long low, high;
    asm("mul %0, %2, %3\n\tumulh %1, %2, %3"
        : "=&r"(low), "=&r"(high)
        : "r"(a), "r"(b));
#endif
    return low + high;
}

int main()
{
    int v = 11, x = 0, y = 0;
    two(3, 4, x, y);
    printf("%d %d %d %d %d %d %llu\n", add(2, 3), bump(2), load(&v), x, y,
           classes(), product(1ULL << 63, 6));
}
