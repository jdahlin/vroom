/* [dcl.init.string]/1, [expr.const]: a constexpr character array initialized
   from a string literal is read by constant evaluation, also in a static
   member's lambda initializer (libc++'s std::text_encoding offset table). */
constexpr char s[] = "ab\0cd";
constexpr int w = s[3];
static_assert(w == 'c');
constexpr char padded[8] = "xy";
static_assert(padded[2] == 0 && padded[7] == 0 && padded[1] == 'y');
constexpr int zeros()
{
    int k = 0;
    for (unsigned i = 0; i < sizeof(s) - 1; i++)
        if (s[i] == 0)
            k++;
    return k;
}
static_assert(zeros() == 1);

struct T {
    static constexpr char str[] = "ab\0cd\0";
    static constexpr unsigned n = 4;
    struct table {
        unsigned short t[n];
    };
    static constexpr table offs = [] {
        table a{};
        unsigned idx = 0;
        for (unsigned short pos = 0; pos < sizeof(str) - 1 && idx < n; pos++)
            if (str[pos] == '\0')
                a.t[idx++] = pos + 1;
        return a;
    }();
};

int main()
{
    if (T::offs.t[0] != 3 || T::offs.t[1] != 6 || T::offs.t[2] != 0)
        return 1;
    if (w != 'c')
        return 2;
    return 0;
}
