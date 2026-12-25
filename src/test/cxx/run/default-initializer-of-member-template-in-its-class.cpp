/* [class.mem]/6, [temp.inst]/3: a member template's specialization that its class has a member of is defined before the
   template's default member initializers are analysed: it has them all the same */
struct Text {
    Text() {}
    Text(const Text &) {}
    ~Text() {}
    int length = 11;
};
struct Plain {
    template <int k> struct Part {
        int value = later + k;
        int after;
    };
    Part<1> part;
    Part<2> parts[2];
    static constexpr int later = 3;
};
struct Variants {
    template <int k> union Part {
        ~Part() {}
        Text text{};
        long *other;
    };
    explicit Variants(int id);
    Part<1> part;
    int id;
};
Variants::Variants(int id) : id(id) {}
struct Kinds {
    template <class T> struct Part {
        T value{later};
        T *self = &value;
        const int fixed = later + 1;
        int bits : 5 = later + 2;
        struct Inner {
            int n = later + 3;
        } inner;
    };
    Part<int> part;
    Part<long> braced{};
    static constexpr int later = 3;
};
__attribute__((noinline)) int dirty()
{
    volatile int used[128];
    for (int i = 0; i < 128; i++)
        used[i] = 77;
    return used[5];
}
__attribute__((noinline)) int plain()
{
    Plain p;
    return p.part.value * 100 + p.parts[1].value;
}
__attribute__((noinline)) int variants()
{
    Variants v(6);
    return v.part.text.length + v.id;
}
__attribute__((noinline)) bool kinds()
{
    Kinds k;
    return k.part.value == 3 && k.part.self == &k.part.value && k.part.fixed == 4 && k.part.bits == 5 &&
           k.part.inner.n == 6 && k.braced.value == 3 && k.braced.fixed == 4;
}
int main()
{
    dirty();
    if (plain() != 405)
        return 1;
    dirty();
    if (variants() != 17)
        return 2;
    dirty();
    return !kinds();
}
