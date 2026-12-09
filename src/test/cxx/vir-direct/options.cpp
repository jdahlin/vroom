/* bench/vcc-vir-x86.py: what -fstack-protector, -ftrivial-auto-var-init=zero,
   -fcf-protection, -fpatchable-function-entry and -finstrument-functions do
   to directly built functions */
extern "C" int printf(const char *, ...);

[[gnu::noinline]] void use(void *p)
{
    asm volatile("" : : "r"(p) : "memory");
}

extern "C" [[gnu::noinline]] int scalar(int a)
{
    int b = a + 1;
    return b;
}

extern "C" __attribute__((no_instrument_function)) int unhooked(int a)
{
    return a;
}

extern "C" int array(int a)
{
    char buffer[4];
    buffer[0] = static_cast<char>(a);
    return buffer[0];
}

extern "C" int address(int a)
{
    int b = a;
    use(&b);
    return b;
}

[[gnu::noinline]] void dirty()
{
    volatile unsigned char s[512];
    for (int i = 0; i < 512; i++)
        s[i] = 0xa5;
}

struct Constructed {
    int set, unset;
    Constructed() : set(1)
    {
    }
};

[[gnu::noinline]] int zeros()
{
    int scalar_one;
    void *pointer;
    double d;
    int list[8];
    Constructed c;
    use(&scalar_one);
    use(&pointer);
    use(&d);
    use(list);
    use(&c);
    return scalar_one + (pointer != nullptr) + static_cast<int>(d) + list[5] +
           c.set + c.unset;
}

extern "C" __attribute__((no_stack_protector)) void unguarded()
{
    char buffer[32];
    use(buffer);
}

extern "C" void left()
{
    __attribute__((uninitialized)) int list[64];
    use(list);
}

int main()
{
    dirty();
    int z = zeros();
    printf("%d %d %d %d\n", scalar(1), array(2), address(3), z);
}
