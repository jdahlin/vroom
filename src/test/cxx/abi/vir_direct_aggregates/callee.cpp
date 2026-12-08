/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

double take_floatunion(FloatUnion v)
{
    return 1 * static_cast<double>(v.two[0]) + 2 * static_cast<double>(v.two[1]);
}

double late_floatunion(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, FloatUnion v, long z, double w)
{
    return 1 * static_cast<double>(v.two[0]) + 2 * static_cast<double>(v.two[1]) + 1000 * (a + g + z) + h + n + 100 * w;
}

FloatUnion make_floatunion()
{
    FloatUnion v = {};
    v.two[0] = 1.5;
    v.two[1] = 2.5;
    return v;
}

double pass_floatunion()
{
    return report_floatunion(make_floatunion());
}

double take_longdoubleunion(LongDoubleUnion v)
{
    return 1 * static_cast<double>(v.l);
}

double late_longdoubleunion(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, LongDoubleUnion v, long z, double w)
{
    return 1 * static_cast<double>(v.l) + 1000 * (a + g + z) + h + n + 100 * w;
}

LongDoubleUnion make_longdoubleunion()
{
    LongDoubleUnion v = {};
    v.l = 77;
    return v;
}

double pass_longdoubleunion()
{
    return report_longdoubleunion(make_longdoubleunion());
}

double take_floatintunion(FloatIntUnion v)
{
    return 1 * static_cast<double>(v.i);
}

double late_floatintunion(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, FloatIntUnion v, long z, double w)
{
    return 1 * static_cast<double>(v.i) + 1000 * (a + g + z) + h + n + 100 * w;
}

FloatIntUnion make_floatintunion()
{
    FloatIntUnion v = {};
    v.i = 91;
    return v;
}

double pass_floatintunion()
{
    return report_floatintunion(make_floatintunion());
}

double take_hfamember(HfaMember v)
{
    return 1 * static_cast<double>(v.u.x) + 2 * static_cast<double>(v.z);
}

double late_hfamember(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, HfaMember v, long z, double w)
{
    return 1 * static_cast<double>(v.u.x) + 2 * static_cast<double>(v.z) + 1000 * (a + g + z) + h + n + 100 * w;
}

HfaMember make_hfamember()
{
    HfaMember v = {};
    v.u.x = 3.5;
    v.z = 4.5;
    return v;
}

double pass_hfamember()
{
    return report_hfamember(make_hfamember());
}

double take_doublefour(DoubleFour v)
{
    return 1 * static_cast<double>(v.d[0]) + 2 * static_cast<double>(v.d[3]);
}

double late_doublefour(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, DoubleFour v, long z, double w)
{
    return 1 * static_cast<double>(v.d[0]) + 2 * static_cast<double>(v.d[3]) + 1000 * (a + g + z) + h + n + 100 * w;
}

DoubleFour make_doublefour()
{
    DoubleFour v = {};
    v.d[0] = 1;
    v.d[3] = 4;
    return v;
}

double pass_doublefour()
{
    return report_doublefour(make_doublefour());
}

double take_wide(Wide v)
{
    return 1 * static_cast<double>(v.l[0]) + 2 * static_cast<double>(v.l[4]);
}

double late_wide(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, Wide v, long z, double w)
{
    return 1 * static_cast<double>(v.l[0]) + 2 * static_cast<double>(v.l[4]) + 1000 * (a + g + z) + h + n + 100 * w;
}

Wide make_wide()
{
    Wide v = {};
    v.l[0] = 5;
    v.l[4] = 9;
    return v;
}

double pass_wide()
{
    return report_wide(make_wide());
}

double take_packed7(Packed7 v)
{
    return 1 * static_cast<double>(v.c) + 2 * static_cast<double>(v.i) + 3 * static_cast<double>(v.s);
}

double late_packed7(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, Packed7 v, long z, double w)
{
    return 1 * static_cast<double>(v.c) + 2 * static_cast<double>(v.i) + 3 * static_cast<double>(v.s) + 1000 * (a + g + z) + h + n + 100 * w;
}

Packed7 make_packed7()
{
    Packed7 v = {};
    v.c = 3;
    v.i = 100000;
    v.s = 321;
    return v;
}

double pass_packed7()
{
    return report_packed7(make_packed7());
}

double take_packed9(Packed9 v)
{
    return 1 * static_cast<double>(v.c) + 2 * static_cast<double>(v.d);
}

double late_packed9(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, Packed9 v, long z, double w)
{
    return 1 * static_cast<double>(v.c) + 2 * static_cast<double>(v.d) + 1000 * (a + g + z) + h + n + 100 * w;
}

Packed9 make_packed9()
{
    Packed9 v = {};
    v.c = 4;
    v.d = 6.5;
    return v;
}

double pass_packed9()
{
    return report_packed9(make_packed9());
}

double take_packedfloats(PackedFloats v)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b);
}

double late_packedfloats(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, PackedFloats v, long z, double w)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b) + 1000 * (a + g + z) + h + n + 100 * w;
}

PackedFloats make_packedfloats()
{
    PackedFloats v = {};
    v.a = 1.5;
    v.b = 8.5;
    return v;
}

double pass_packedfloats()
{
    return report_packedfloats(make_packedfloats());
}

double take_bits(Bits v)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b) + 3 * static_cast<double>(v.c);
}

double late_bits(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, Bits v, long z, double w)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b) + 3 * static_cast<double>(v.c) + 1000 * (a + g + z) + h + n + 100 * w;
}

Bits make_bits()
{
    Bits v = {};
    v.a = 2;
    v.b = 1000;
    v.c = 123456789;
    return v;
}

double pass_bits()
{
    return report_bits(make_bits());
}

double take_zerowidth(ZeroWidth v)
{
    return 1 * static_cast<double>(v.f) + 2 * static_cast<double>(v.g);
}

double late_zerowidth(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, ZeroWidth v, long z, double w)
{
    return 1 * static_cast<double>(v.f) + 2 * static_cast<double>(v.g) + 1000 * (a + g + z) + h + n + 100 * w;
}

ZeroWidth make_zerowidth()
{
    ZeroWidth v = {};
    v.f = 2.5;
    v.g = 7.5;
    return v;
}

double pass_zerowidth()
{
    return report_zerowidth(make_zerowidth());
}

double take_floatbits(FloatBits v)
{
    return 1 * static_cast<double>(v.f) + 2 * static_cast<double>(v.x);
}

double late_floatbits(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, FloatBits v, long z, double w)
{
    return 1 * static_cast<double>(v.f) + 2 * static_cast<double>(v.x) + 1000 * (a + g + z) + h + n + 100 * w;
}

FloatBits make_floatbits()
{
    FloatBits v = {};
    v.f = 9.5;
    v.x = 100;
    return v;
}

double pass_floatbits()
{
    return report_floatbits(make_floatbits());
}

double take_doublebits(DoubleBits v)
{
    return 1 * static_cast<double>(v.d) + 2 * static_cast<double>(v.b);
}

double late_doublebits(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, DoubleBits v, long z, double w)
{
    return 1 * static_cast<double>(v.d) + 2 * static_cast<double>(v.b) + 1000 * (a + g + z) + h + n + 100 * w;
}

DoubleBits make_doublebits()
{
    DoubleBits v = {};
    v.d = 11.5;
    v.b = 13;
    return v;
}

double pass_doublebits()
{
    return report_doublebits(make_doublebits());
}

double take_straddle(Straddle v)
{
    return 1 * static_cast<double>(v.c[5]) + 2 * static_cast<double>(v.x);
}

double late_straddle(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, Straddle v, long z, double w)
{
    return 1 * static_cast<double>(v.c[5]) + 2 * static_cast<double>(v.x) + 1000 * (a + g + z) + h + n + 100 * w;
}

Straddle make_straddle()
{
    Straddle v = {};
    v.c[5] = 6;
    v.x = 70000;
    return v;
}

double pass_straddle()
{
    return report_straddle(make_straddle());
}

double take_unnamed(Unnamed v)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b);
}

double late_unnamed(long a, long b, long c, long d, long e, long f, long g, double h, double i, double j, double k, double l, double m, double n, Unnamed v, long z, double w)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b) + 1000 * (a + g + z) + h + n + 100 * w;
}

Unnamed make_unnamed()
{
    Unnamed v = {};
    v.a = 5;
    v.b = 6;
    return v;
}

double pass_unnamed()
{
    return report_unnamed(make_unnamed());
}
