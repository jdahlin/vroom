/* Bit-fields as the front end writes them, a pair of shifts or of masks, are one instruction
 * (vir/pass/simplify/rules.cpp: field_read, field_overwritten).
 *
 * Why: Skia's paint and path headers are bit-fields, read and set in every draw.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * NO-MATCH: low: \tsh[lr]
 * MATCH: low: \tand[lq]\t\$31
 * NO-MATCH: set_all: \tand
 * MATCH: set_all: \tor[lb]\t\$
 * MATCH: signed_low: \tsar
 */
struct Bits {
    unsigned a : 5;
    unsigned b : 3;
    unsigned c : 24;
};
struct Signed {
    int a : 5;
    int b : 27;
};
extern "C" unsigned low(Bits x)
{
    return x.a;
}
extern "C" void set_all(Bits *x)
{
    x->b = 7;
}
extern "C" int signed_low(Signed x)
{
    return x.a;
}
