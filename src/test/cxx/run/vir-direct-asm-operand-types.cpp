// asm operands: a matching input of another width than its output, and
// vectors of 8 bytes in vector and general registers.
extern "C" int printf(const char *, ...);
typedef unsigned char v8qi __attribute__((vector_size(8)));

__attribute__((noinline)) int low(long long x)
{
    int i;
#if defined(__aarch64__) || defined(__x86_64__)
    asm("" : "=r"(i) : "0"(x));
#endif
    return i;
}

__attribute__((noinline)) long long through(int *p)
{
    long long x;
    asm("" : "=r"(x) : "0"(p));
    return x - reinterpret_cast<long long>(p);
}

__attribute__((noinline)) v8qi in_vector_register(v8qi v)
{
    v8qi r;
#ifdef __aarch64__
    asm("add %0.8b, %1.8b, %1.8b" : "=w"(r) : "w"(v));
#else
    r = v + v;
#endif
    return r;
}

__attribute__((noinline)) unsigned long long in_general_register(v8qi v)
{
    unsigned long long r;
    asm("mov %0, %1" : "=r"(r) : "r"(v));
    asm("" : "+r"(r));
    return r;
}

int main()
{
    int here = 0;
    v8qi v = {1, 2, 3, 4, 5, 6, 7, 200};
    v8qi d = in_vector_register(v);
    printf("%d %lld %d %d %llx\n", low(0x1234567889abcdefLL), through(&here),
           d[0], d[7], in_general_register(v));
}
