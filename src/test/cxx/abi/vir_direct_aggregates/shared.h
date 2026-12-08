#pragma once

union FloatUnion { float one; float two[2]; };
double take_floatunion(FloatUnion v);
double late_floatunion(long, long, long, long, long, long, long, double, double, double, double, double, double, double, FloatUnion v, long z, double w);
FloatUnion make_floatunion();
double report_floatunion(FloatUnion v);
double pass_floatunion();

union LongDoubleUnion { double d; long l; };
double take_longdoubleunion(LongDoubleUnion v);
double late_longdoubleunion(long, long, long, long, long, long, long, double, double, double, double, double, double, double, LongDoubleUnion v, long z, double w);
LongDoubleUnion make_longdoubleunion();
double report_longdoubleunion(LongDoubleUnion v);
double pass_longdoubleunion();

union FloatIntUnion { float f; int i; };
double take_floatintunion(FloatIntUnion v);
double late_floatintunion(long, long, long, long, long, long, long, double, double, double, double, double, double, double, FloatIntUnion v, long z, double w);
FloatIntUnion make_floatintunion();
double report_floatintunion(FloatIntUnion v);
double pass_floatintunion();

struct HfaMember { union { float x; float y; } u; float z; };
double take_hfamember(HfaMember v);
double late_hfamember(long, long, long, long, long, long, long, double, double, double, double, double, double, double, HfaMember v, long z, double w);
HfaMember make_hfamember();
double report_hfamember(HfaMember v);
double pass_hfamember();

union DoubleFour { double d[4]; double first; };
double take_doublefour(DoubleFour v);
double late_doublefour(long, long, long, long, long, long, long, double, double, double, double, double, double, double, DoubleFour v, long z, double w);
DoubleFour make_doublefour();
double report_doublefour(DoubleFour v);
double pass_doublefour();

union Wide { long l[5]; char c; };
double take_wide(Wide v);
double late_wide(long, long, long, long, long, long, long, double, double, double, double, double, double, double, Wide v, long z, double w);
Wide make_wide();
double report_wide(Wide v);
double pass_wide();

struct __attribute__((packed)) Packed7 { char c; int i; short s; };
double take_packed7(Packed7 v);
double late_packed7(long, long, long, long, long, long, long, double, double, double, double, double, double, double, Packed7 v, long z, double w);
Packed7 make_packed7();
double report_packed7(Packed7 v);
double pass_packed7();

struct __attribute__((packed)) Packed9 { char c; double d; };
double take_packed9(Packed9 v);
double late_packed9(long, long, long, long, long, long, long, double, double, double, double, double, double, double, Packed9 v, long z, double w);
Packed9 make_packed9();
double report_packed9(Packed9 v);
double pass_packed9();

struct __attribute__((packed)) PackedFloats { float a; float b; };
double take_packedfloats(PackedFloats v);
double late_packedfloats(long, long, long, long, long, long, long, double, double, double, double, double, double, double, PackedFloats v, long z, double w);
PackedFloats make_packedfloats();
double report_packedfloats(PackedFloats v);
double pass_packedfloats();

struct Bits { int a : 8; int b : 16; long c : 32; };
double take_bits(Bits v);
double late_bits(long, long, long, long, long, long, long, double, double, double, double, double, double, double, Bits v, long z, double w);
Bits make_bits();
double report_bits(Bits v);
double pass_bits();

struct ZeroWidth { float f; int : 0; float g; };
double take_zerowidth(ZeroWidth v);
double late_zerowidth(long, long, long, long, long, long, long, double, double, double, double, double, double, double, ZeroWidth v, long z, double w);
ZeroWidth make_zerowidth();
double report_zerowidth(ZeroWidth v);
double pass_zerowidth();

struct FloatBits { float f; int x : 8; };
double take_floatbits(FloatBits v);
double late_floatbits(long, long, long, long, long, long, long, double, double, double, double, double, double, double, FloatBits v, long z, double w);
FloatBits make_floatbits();
double report_floatbits(FloatBits v);
double pass_floatbits();

struct DoubleBits { double d; long b : 5; };
double take_doublebits(DoubleBits v);
double late_doublebits(long, long, long, long, long, long, long, double, double, double, double, double, double, double, DoubleBits v, long z, double w);
DoubleBits make_doublebits();
double report_doublebits(DoubleBits v);
double pass_doublebits();

struct __attribute__((packed)) Straddle { char c[6]; int x : 32; };
double take_straddle(Straddle v);
double late_straddle(long, long, long, long, long, long, long, double, double, double, double, double, double, double, Straddle v, long z, double w);
Straddle make_straddle();
double report_straddle(Straddle v);
double pass_straddle();

struct Unnamed { int a : 4; int : 8; int b : 4; };
double take_unnamed(Unnamed v);
double late_unnamed(long, long, long, long, long, long, long, double, double, double, double, double, double, double, Unnamed v, long z, double w);
Unnamed make_unnamed();
double report_unnamed(Unnamed v);
double pass_unnamed();
