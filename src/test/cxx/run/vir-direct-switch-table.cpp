// [stmt.switch]: a switch of four or more labels is one VIR switch (the
// target's jump table, bit set or search), over every selector width and
// sign, GNU case ranges (also across the sign), labels that share a block and
// a fallthrough.
/* cxx-run-vflags: -fvir-cxx=only */
int narrow_signed(signed char c)
{
    switch (c) {
    case -128:
        return 1;
    case -1:
    case 0:
        return 2;
    case 1 ... 5:
        return 3;
    case 127:
        return 4;
    default:
        return 0;
    }
}
int narrow_unsigned(unsigned char c)
{
    switch (c) {
    case 0:
        return 1;
    case 100 ... 200:
        return 2;
    case 255:
    case 254:
        return 3;
    case 7:
        return 4;
    }
    return 0;
}
int range_across_sign(int v)
{
    switch (v) {
    case -3 ... 3:
        return 1;
    case 100:
        return 2;
    case 2147483647:
        return 3;
    case -2147483647 - 1:
        return 4;
    }
    return 0;
}
long wide(long v)
{
    switch (v) {
    case 0:
        return 10;
    case 0x100000000L:
        return 11;
    case -0x100000000L ... -0xfffffffeL:
        return 12;
    case 0x7fffffffffffffffL:
        return 13;
    case -0x7fffffffffffffffL - 1:
        return 14;
    default:
        return 15;
    }
}
unsigned long wide_unsigned(unsigned long v)
{
    switch (v) {
    case 1:
        return 1;
    case 0xffffffffffffffffUL:
        return 2;
    case 0x8000000000000000UL ... 0x8000000000000010UL:
        return 3;
    case 77:
        return 4;
    }
    return 0;
}
int fallthrough(int v)
{
    int r = 0;
    switch (v) {
    case 1:
        r += 1;
    case 2:
        r += 10;
    case 3:
    case 4:
        r += 100;
        break;
    case 9:
        r = 9;
    }
    return r;
}
int main()
{
    int bad = 0;
    bad += narrow_signed(-128) != 1 || narrow_signed(-1) != 2 ||
           narrow_signed(0) != 2 || narrow_signed(3) != 3 ||
           narrow_signed(127) != 4 || narrow_signed(-2) != 0 ||
           narrow_signed(6) != 0;
    bad += narrow_unsigned(0) != 1 || narrow_unsigned(150) != 2 ||
           narrow_unsigned(255) != 3 || narrow_unsigned(254) != 3 ||
           narrow_unsigned(7) != 4 || narrow_unsigned(99) != 0 ||
           narrow_unsigned(201) != 0;
    bad += range_across_sign(-3) != 1 || range_across_sign(0) != 1 ||
           range_across_sign(3) != 1 || range_across_sign(100) != 2 ||
           range_across_sign(2147483647) != 3 ||
           range_across_sign(-2147483647 - 1) != 4 ||
           range_across_sign(4) != 0 || range_across_sign(-4) != 0;
    bad += wide(0) != 10 || wide(0x100000000L) != 11 ||
           wide(-0xffffffffL) != 12 || wide(0x7fffffffffffffffL) != 13 ||
           wide(-0x7fffffffffffffffL - 1) != 14 || wide(5) != 15;
    bad += wide_unsigned(1) != 1 || wide_unsigned(~0UL) != 2 ||
           wide_unsigned(0x8000000000000008UL) != 3 ||
           wide_unsigned(77) != 4 || wide_unsigned(78) != 0;
    bad += fallthrough(1) != 111 || fallthrough(2) != 110 ||
           fallthrough(3) != 100 || fallthrough(4) != 100 ||
           fallthrough(9) != 9 || fallthrough(5) != 0;
    return bad;
}
