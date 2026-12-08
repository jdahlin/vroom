/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

double report_floatunion(FloatUnion v)
{
    return 1 * static_cast<double>(v.two[0]) + 2 * static_cast<double>(v.two[1]);
}

double report_longdoubleunion(LongDoubleUnion v)
{
    return 1 * static_cast<double>(v.l);
}

double report_floatintunion(FloatIntUnion v)
{
    return 1 * static_cast<double>(v.i);
}

double report_hfamember(HfaMember v)
{
    return 1 * static_cast<double>(v.u.x) + 2 * static_cast<double>(v.z);
}

double report_doublefour(DoubleFour v)
{
    return 1 * static_cast<double>(v.d[0]) + 2 * static_cast<double>(v.d[3]);
}

double report_wide(Wide v)
{
    return 1 * static_cast<double>(v.l[0]) + 2 * static_cast<double>(v.l[4]);
}

double report_packed7(Packed7 v)
{
    return 1 * static_cast<double>(v.c) + 2 * static_cast<double>(v.i) + 3 * static_cast<double>(v.s);
}

double report_packed9(Packed9 v)
{
    return 1 * static_cast<double>(v.c) + 2 * static_cast<double>(v.d);
}

double report_packedfloats(PackedFloats v)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b);
}

double report_bits(Bits v)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b) + 3 * static_cast<double>(v.c);
}

double report_zerowidth(ZeroWidth v)
{
    return 1 * static_cast<double>(v.f) + 2 * static_cast<double>(v.g);
}

double report_floatbits(FloatBits v)
{
    return 1 * static_cast<double>(v.f) + 2 * static_cast<double>(v.x);
}

double report_doublebits(DoubleBits v)
{
    return 1 * static_cast<double>(v.d) + 2 * static_cast<double>(v.b);
}

double report_straddle(Straddle v)
{
    return 1 * static_cast<double>(v.c[5]) + 2 * static_cast<double>(v.x);
}

double report_unnamed(Unnamed v)
{
    return 1 * static_cast<double>(v.a) + 2 * static_cast<double>(v.b);
}

int main()
{
    {
        FloatUnion v = {};
        v.two[0] = 1.5;
        v.two[1] = 2.5;
        printf("FloatUnion %g %g %g %g %g\n", take_floatunion(v),
               late_floatunion(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_floatunion(make_floatunion()), pass_floatunion(), take_floatunion(make_floatunion()));
    }
    {
        LongDoubleUnion v = {};
        v.l = 77;
        printf("LongDoubleUnion %g %g %g %g %g\n", take_longdoubleunion(v),
               late_longdoubleunion(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_longdoubleunion(make_longdoubleunion()), pass_longdoubleunion(), take_longdoubleunion(make_longdoubleunion()));
    }
    {
        FloatIntUnion v = {};
        v.i = 91;
        printf("FloatIntUnion %g %g %g %g %g\n", take_floatintunion(v),
               late_floatintunion(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_floatintunion(make_floatintunion()), pass_floatintunion(), take_floatintunion(make_floatintunion()));
    }
    {
        HfaMember v = {};
        v.u.x = 3.5;
        v.z = 4.5;
        printf("HfaMember %g %g %g %g %g\n", take_hfamember(v),
               late_hfamember(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_hfamember(make_hfamember()), pass_hfamember(), take_hfamember(make_hfamember()));
    }
    {
        DoubleFour v = {};
        v.d[0] = 1;
        v.d[3] = 4;
        printf("DoubleFour %g %g %g %g %g\n", take_doublefour(v),
               late_doublefour(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_doublefour(make_doublefour()), pass_doublefour(), take_doublefour(make_doublefour()));
    }
    {
        Wide v = {};
        v.l[0] = 5;
        v.l[4] = 9;
        printf("Wide %g %g %g %g %g\n", take_wide(v),
               late_wide(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_wide(make_wide()), pass_wide(), take_wide(make_wide()));
    }
    {
        Packed7 v = {};
        v.c = 3;
        v.i = 100000;
        v.s = 321;
        printf("Packed7 %g %g %g %g %g\n", take_packed7(v),
               late_packed7(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_packed7(make_packed7()), pass_packed7(), take_packed7(make_packed7()));
    }
    {
        Packed9 v = {};
        v.c = 4;
        v.d = 6.5;
        printf("Packed9 %g %g %g %g %g\n", take_packed9(v),
               late_packed9(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_packed9(make_packed9()), pass_packed9(), take_packed9(make_packed9()));
    }
    {
        PackedFloats v = {};
        v.a = 1.5;
        v.b = 8.5;
        printf("PackedFloats %g %g %g %g %g\n", take_packedfloats(v),
               late_packedfloats(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_packedfloats(make_packedfloats()), pass_packedfloats(), take_packedfloats(make_packedfloats()));
    }
    {
        Bits v = {};
        v.a = 2;
        v.b = 1000;
        v.c = 123456789;
        printf("Bits %g %g %g %g %g\n", take_bits(v),
               late_bits(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_bits(make_bits()), pass_bits(), take_bits(make_bits()));
    }
    {
        ZeroWidth v = {};
        v.f = 2.5;
        v.g = 7.5;
        printf("ZeroWidth %g %g %g %g %g\n", take_zerowidth(v),
               late_zerowidth(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_zerowidth(make_zerowidth()), pass_zerowidth(), take_zerowidth(make_zerowidth()));
    }
    {
        FloatBits v = {};
        v.f = 9.5;
        v.x = 100;
        printf("FloatBits %g %g %g %g %g\n", take_floatbits(v),
               late_floatbits(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_floatbits(make_floatbits()), pass_floatbits(), take_floatbits(make_floatbits()));
    }
    {
        DoubleBits v = {};
        v.d = 11.5;
        v.b = 13;
        printf("DoubleBits %g %g %g %g %g\n", take_doublebits(v),
               late_doublebits(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_doublebits(make_doublebits()), pass_doublebits(), take_doublebits(make_doublebits()));
    }
    {
        Straddle v = {};
        v.c[5] = 6;
        v.x = 70000;
        printf("Straddle %g %g %g %g %g\n", take_straddle(v),
               late_straddle(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_straddle(make_straddle()), pass_straddle(), take_straddle(make_straddle()));
    }
    {
        Unnamed v = {};
        v.a = 5;
        v.b = 6;
        printf("Unnamed %g %g %g %g %g\n", take_unnamed(v),
               late_unnamed(1, 2, 3, 4, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, v, 8, 9),
               report_unnamed(make_unnamed()), pass_unnamed(), take_unnamed(make_unnamed()));
    }
    return 0;
}
