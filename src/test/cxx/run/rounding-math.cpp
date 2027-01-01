//% flags -frounding-math
//% requires arch=x86_64
// #2251: an operation that rounds is computed in the mode of its time, also of
// constants; a constant expression rounds to nearest.
static void rounds(unsigned mode)
{
    unsigned control;
    __asm__ volatile("stmxcsr %0" : "=m"(control));
    control = (control & ~0x6000u) | mode << 13;
    __asm__ volatile("ldmxcsr %0" : : "m"(control));
}

__attribute__((noinline)) double third() { return 1.0 / 3.0; }
__attribute__((noinline)) float tenth() { return 0.1; }
__attribute__((noinline)) float whole() { return 16777217; }
__attribute__((noinline)) double named()
{
    const double k = 1.0 / 3.0;
    return k;
}
__attribute__((noinline)) double constant()
{
    constexpr double k = 1.0 / 3.0;
    return k;
}
double at_namespace = 1.0 / 3.0;

int main()
{
    enum { Nearest, Down, Up };
    rounds(Down);
    double down = third(), named_down = named(), constant_down = constant();
    float tenth_down = tenth(), whole_down = whole();
    rounds(Up);
    double up = third(), named_up = named(), constant_up = constant();
    float tenth_up = tenth(), whole_up = whole();
    rounds(Nearest);
    return !(down < up && named_down < named_up && constant_down == constant_up &&
             tenth_down < tenth_up && whole_down == 16777216.0f &&
             whole_up == 16777218.0f && at_namespace == constant_up);
}
