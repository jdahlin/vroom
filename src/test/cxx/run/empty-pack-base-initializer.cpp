// [class.base.init]: a base initialized by an expansion of a pack of no
// elements, an empty base and one with members and no constructor.
struct empty {};
struct plain {
    int value;
};

template <class Next> struct wrap : Next {
    template <class... Args> explicit wrap(Args... args) : Next(args...), own(5) {}
    int own;
};

__attribute__((noinline)) void dirty()
{
    volatile unsigned char fill[256];
    for (int i = 0; i < 256; i++)
        fill[i] = 0xa5;
}

__attribute__((noinline)) int use()
{
    wrap<empty> a;
    wrap<plain> b;
    return a.own == 5 && b.own == 5 && b.value == 0 ? 0 : 1;
}

int main()
{
    dirty();
    return use();
}
