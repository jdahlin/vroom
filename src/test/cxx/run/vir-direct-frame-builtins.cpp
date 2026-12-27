//% skip when=os:emscripten why=WebAssembly has no return address (__builtin_return_address is 0)
//% flags -fvir-cxx=only
/* builtins the direct builder makes: the stack frame's, subtraction with
   borrow, bit_ceil, floating classification, atomics of pointers */
typedef __SIZE_TYPE__ size_t;

__attribute__((noinline)) static int sum(int n)
{
    int *a = static_cast<int *>(__builtin_alloca(n * sizeof(int)));
    for (int i = 0; i < n; i++)
        a[i] = i;
    int s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}
__attribute__((noinline)) static void *frame()
{
    return __builtin_frame_address(0);
}
__attribute__((noinline)) static void *from()
{
    return __builtin_return_address(0);
}
__attribute__((noinline)) static int borrow(unsigned char x, unsigned char y,
                                            unsigned char c)
{
    unsigned char out = 9;
    unsigned char r = __builtin_subcb(x, y, c, &out);
    return r * 10 + out;
}
__attribute__((noinline)) static int carry(unsigned char x, unsigned char y,
                                           unsigned char c)
{
    unsigned char out = 9;
    unsigned char r = __builtin_addcb(x, y, c, &out);
    return r * 10 + out;
}
__attribute__((noinline)) static unsigned ceil32(unsigned x)
{
    return __builtin_stdc_bit_ceil(x);
}
__attribute__((noinline)) static unsigned long long
ceil64(unsigned long long x)
{
    return __builtin_stdc_bit_ceil(x);
}
__attribute__((noinline)) static int classes(double x)
{
    return !!__builtin_isnormal(x) * 100 + !!__builtin_issubnormal(x) * 10 +
           !!__builtin_isunordered(x, 1.0);
}
static int a[3] = {1, 2, 3};
static _Atomic(int *) shared;

__attribute__((noinline)) static int pointers(_Atomic(int *) &p)
{
    __c11_atomic_init(&p, a);
    int *expected = a + 2;
    if (__c11_atomic_compare_exchange_strong(&p, &expected, a + 1, 5, 5) ||
        expected != a)
        return 1;
    if (!__c11_atomic_compare_exchange_strong(&p, &expected, a + 1, 5, 5))
        return 2;
    if (__c11_atomic_exchange(&p, a + 2, 5) != a + 1)
        return 3;
    __c11_atomic_store(&p, a, 5);
    return __c11_atomic_load(&p, 5) != a;
}

int main()
{
    if (sum(10) != 45)
        return 1;
    if (!frame() || !from())
        return 2;
    if (borrow(0, 0, 1) != 2551 || borrow(5, 2, 1) != 20 ||
        borrow(1, 2, 0) != 2551)
        return 3;
    if (carry(255, 0, 1) != 1 || carry(200, 100, 0) != 441)
        return 4;
    if (ceil32(0) != 1 || ceil32(1) != 1 || ceil32(5) != 8 ||
        ceil32(0x80000000u) != 0x80000000u || ceil32(0x80000001u) != 0)
        return 5;
    if (ceil64(3) != 4 || ceil64(0x8000000000000001ull) != 0)
        return 6;
    volatile double zero = 0;
    if (classes(1.0) != 100 || classes(-1.0) != 100 || classes(0.0) != 0 ||
        classes(4.9e-324) != 10 || classes(1.0 / zero) != 0 ||
        classes(zero / zero) != 1)
        return 7;
    return pointers(shared);
}
