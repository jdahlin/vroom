// An int16_t -1 converted to unsigned int is UINT_MAX (sign-extended to
// 32 bits), and that converted to a 64-bit unsigned integer is
// 0xffffffff, zero-extended ([conv.integral]/3), equal to UINT_MAX
// converted the same way ([expr.eq]).  LLVM's hexDigitValue returns its
// int16_t table entry as unsigned; IEEEFloat::convertFromHexadecimalString
// stops at the exponent's 'p' by hex_value == UINT_MAX with an
// integerPart (uint64_t) hex_value.
struct table {
    short lut[256] = {};
    constexpr table()
    {
        for (int i = 0; i < 256; i++)
            lut[i] = -1;
        for (int i = 0; i < 10; i++)
            lut['0' + i] = i;
        for (int i = 0; i < 6; i++) {
            lut['a' + i] = 10 + i;
            lut['A' + i] = 10 + i;
        }
    }
};
static inline unsigned digit(char c)
{
    constexpr table t;
    return t.lut[static_cast<unsigned char>(c)];
}
static int digits(const char *p, unsigned long long *out)
{
    int n = 0;
    *out = 0;
    for (; *p; p++) {
        unsigned long long v;
        v = digit(*p);
        if (v == ~0u)
            break;
        *out = (*out << 4) | v;
        n++;
    }
    return n;
}
int main()
{
    unsigned long long v;
    if (digits("1p+42", &v) != 1 || v != 1)
        return 1;
    if (digits("c60f1p-3", &v) != 5 || v != 0xc60f1)
        return 2;
    return 0;
}
