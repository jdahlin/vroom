//% skip when=os:emscripten why=its assembly is x86-64's or arm64's
// [ext:gnu_asm_statements] an asm statement in an always_inline function,
// two copies of it in one caller
//% flags -fvir-cxx=only
__attribute__((always_inline)) inline long long copy(long long v)
{
    long long out;
#ifdef __x86_64__
    asm("mov %1, %0" : "=r"(out) : "r"(v));
#else
    asm("mov %0, %1" : "=r"(out) : "r"(v));
#endif
    asm volatile("" ::: "memory");
    return out;
}

__attribute__((always_inline)) inline long long twice(long long v)
{
    return copy(v) + copy(v + 1);
}

int main()
{
    volatile long long v = 0x100000014L;
    return copy(v) != 0x100000014L || twice(v) != 0x100000014L + 0x100000015L;
}
