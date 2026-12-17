// [basic.def.odr]/4: an lvalue-to-rvalue conversion applied to a conditional
// expression whose branch is a static const integral data member initialized
// in its class does not odr-use that member (no out-of-class definition).
struct Clamp {
    static const int kMax = 255;
    int value;
    Clamp(int n) : value(n > kMax ? kMax : n) {}
};

template <unsigned long N>
struct Fixed {
    static const unsigned long kSize = N;
    static unsigned long pick(bool use_max, unsigned long n)
    {
        return use_max ? kSize : n;
    }
};

int main()
{
    Clamp a(300), b(42);
    if (a.value != 255 || b.value != 42)
        return 1;
    if (Fixed<1024ul>::pick(true, 7) != 1024ul)
        return 2;
    if (Fixed<1024ul>::pick(false, 7) != 7ul)
        return 3;
    return 0;
}
