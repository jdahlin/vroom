// x86-operators (arch/x64/vir/operators.cpp): 2^31 is no 32-bit immediate, -2^31 is one: a sum
// of 2^31 is a difference of its negation, and the reverse (the rounding of a fixed-point number
// in Skia's SkMaskBlurFilter, whose loop has no register for the constant).  A constant one
// larger, a 32-bit sum and an exclusive or stay as they are.
// ROW: x86-operators
// TARGETS: x64
// STAGE: x86-operators
// COUNT: sum: = sub : 1
// COUNT: sum: = add : 0
// COUNT: difference: = add : 1
// COUNT: difference: = sub : 0
// COUNT: twice: = sub : 2
// COUNT: larger: = sub : 0
// COUNT: larger: = add : 1
// COUNT: narrow: = sub : 0
// COUNT: exclusive: = sub : 0
unsigned long sum(unsigned long x) { return x + 0x80000000ul; }
unsigned long difference(unsigned long x) { return x - 0x80000000ul; }
unsigned long twice(unsigned long x, unsigned long y)
{
    return (x + 0x80000000ul) * (y + 0x80000000ul);
}
unsigned long larger(unsigned long x) { return x + 0x80000001ul; }
unsigned narrow(unsigned x, unsigned y) { return x * y + 0x80000000u; }
unsigned long exclusive(unsigned long x) { return x ^ 0x80000000ul; }
